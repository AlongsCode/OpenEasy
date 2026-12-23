// EDK v2 方法绑定（330..436）
#include "common.hpp"

using mv_lib::MvHandle;
using mv_lib::ModelHandle;

static std::string w_ReadStringAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().ReadStringAddr(p0, p1, p2, p3);
}
MV_DUAL_METHOD(330, ReadStringAddr, w_ReadStringAddr, "按数值地址只读文本", "ReadStringAddr", "直接按 64 位数值地址只读目标进程字符串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_WriteDataAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::string_view p2) {
    return me->get().WriteDataAddr(p0, p1, p2);
}
MV_DUAL_METHOD(331, WriteDataAddr, w_WriteDataAddr, "兼容按地址写字节串", "WriteDataAddr", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("数据", "数据内容、缓冲地址或特征码"))

static std::int32_t w_WriteDoubleAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, double p2) {
    return me->get().WriteDoubleAddr(p0, p1, p2);
}
MV_DUAL_METHOD(332, WriteDoubleAddr, w_WriteDoubleAddr, "兼容按地址写双精度", "WriteDoubleAddr", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteFloatAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, float p2) {
    return me->get().WriteFloatAddr(p0, p1, p2);
}
MV_DUAL_METHOD(333, WriteFloatAddr, w_WriteFloatAddr, "兼容按地址写单精度", "WriteFloatAddr", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteIntAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::int64_t p3) {
    return me->get().WriteIntAddr(p0, p1, p2, p3);
}
MV_DUAL_METHOD(334, WriteIntAddr, w_WriteIntAddr, "兼容按地址写整数", "WriteIntAddr", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteStringAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::string_view p3) {
    return me->get().WriteStringAddr(p0, p1, p2, p3);
}
MV_DUAL_METHOD(335, WriteStringAddr, w_WriteStringAddr, "兼容按地址写文本", "WriteStringAddr", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_Delays(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().Delays(p0, p1);
}
MV_DUAL_METHOD(336, Delays, w_Delays, "随机范围延时", "Delays", "在 [最小毫秒, 最大毫秒] 范围内随机延时休眠。", edk::arg("最小毫秒", "随机延时下限（毫秒）"), edk::arg("最大毫秒", "随机延时上限（毫秒）"))

static std::int32_t w_FindColorBlock(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, std::int32_t p7, std::int32_t p8, edk::byref<std::int32_t> p9, edk::byref<std::int32_t> p10) {
    std::int32_t v9 = p9.get();
    std::int32_t v10 = p10.get();
    auto r = me->get().FindColorBlock(p0, p1, p2, p3, p4, p5, p6, p7, p8, v9, v10);
    p9.set(v9);
    p10.set(v10);
    return r;
}
MV_DUAL_METHOD(337, FindColorBlock, w_FindColorBlock, "查找色块", "FindColorBlock", "使用二维积分图 O(1) 窗口求和快速查找满足颜色点数的矩形色块。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("数量", "数量阈值或线程数"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindColorBlockEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, std::int32_t p7, std::int32_t p8) {
    return me->get().FindColorBlockEx(p0, p1, p2, p3, p4, p5, p6, p7, p8);
}
MV_DUAL_METHOD(338, FindColorBlockEx, w_FindColorBlockEx, "查找色块全部", "FindColorBlockEx", "查找区域内全部满足条件的色块左上角坐标，返回 x列表|y列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("数量", "数量阈值或线程数"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::int32_t w_OpenProcess(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().OpenProcess(p0);
}
MV_DUAL_METHOD(339, OpenProcess, w_OpenProcess, "只读打开进程句柄", "OpenProcess", "以只读查询权限打开指定 PID 进程并返回系统句柄。", edk::arg("进程ID", "目标进程 PID"))

static std::string w_EnumIniSection(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().EnumIniSection(p0);
}
MV_DUAL_METHOD(340, EnumIniSection, w_EnumIniSection, "枚举INI全部节名", "EnumIniSection", "枚举标准 INI 文件中的所有节名（以 | 分隔）。", edk::arg("文件路径", "本地文件路径"))

static std::string w_EnumIniSectionPwd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().EnumIniSectionPwd(p0, p1);
}
MV_DUAL_METHOD(341, EnumIniSectionPwd, w_EnumIniSectionPwd, "枚举加密INI节名", "EnumIniSectionPwd", "解密后枚举加密 INI 文件中的所有节名（以 | 分隔）。", edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::string w_EnumIniKey(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().EnumIniKey(p0, p1);
}
MV_DUAL_METHOD(342, EnumIniKey, w_EnumIniKey, "枚举INI指定节键名", "EnumIniKey", "枚举标准 INI 文件指定节下的全部键名（以 | 分隔）。", edk::arg("节名", "INI 配置节名"), edk::arg("文件路径", "本地文件路径"))

static std::string w_EnumIniKeyPwd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().EnumIniKeyPwd(p0, p1, p2);
}
MV_DUAL_METHOD(343, EnumIniKeyPwd, w_EnumIniKeyPwd, "枚举加密INI键名", "EnumIniKeyPwd", "解密后枚举加密 INI 指定节下的全部键名（以 | 分隔）。", edk::arg("节名", "INI 配置节名"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_SwitchBindWindow(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SwitchBindWindow(p0);
}
MV_DUAL_METHOD(344, SwitchBindWindow, w_SwitchBindWindow, "切换绑定目标窗口", "SwitchBindWindow", "保持当前截图/输入模式不变，快速切换绑定的窗口句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_InitCri(edk::self<MvHandle> me) {
    return me->get().InitCri();
}
MV_DUAL_METHOD(345, InitCri, w_InitCri, "初始化临界区", "InitCri", "初始化线程同步临界区。")

static std::int32_t w_SendStringIme2(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2) {
    return me->get().SendStringIme2(p0, p1, p2);
}
MV_DUAL_METHOD(346, SendStringIme2, w_SendStringIme2, "高级输入法发送文本", "SendStringIme2", "按模式通过 WM_IME_CHAR(0) 或 Unicode SendInput(1) 发送文本。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文本", "字符串内容"), edk::arg("模式", "操作模式编号"))

static std::string w_EnumWindowByProcessId(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::int32_t p3) {
    return me->get().EnumWindowByProcessId(p0, p1, p2, p3);
}
MV_DUAL_METHOD(347, EnumWindowByProcessId, w_EnumWindowByProcessId, "按进程ID枚举窗口", "EnumWindowByProcessId", "按进程 PID、标题、类名和过滤条件枚举匹配窗口句柄列表。", edk::arg("进程ID", "目标进程 PID"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("过滤标志", "窗口过滤位掩码（1标题 2类名 4顶层 8无主 16可见）"))

static std::string w_GetDisplayInfo(edk::self<MvHandle> me) {
    return me->get().GetDisplayInfo();
}
MV_DUAL_METHOD(348, GetDisplayInfo, w_GetDisplayInfo, "取当前截图模式信息", "GetDisplayInfo", "返回当前对象正在使用的画面捕获模式描述字符串。")

static std::int32_t w_EnableFontSmooth(edk::self<MvHandle> me) {
    return me->get().EnableFontSmooth();
}
MV_DUAL_METHOD(349, EnableFontSmooth, w_EnableFontSmooth, "开启系统字体平滑", "EnableFontSmooth", "启用系统级字体边缘平滑渲染。")

static std::string w_OcrExOne(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().OcrExOne(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(350, OcrExOne, w_OcrExOne, "识别文字整合坐标", "OcrExOne", "识别区域文本并按 完整文本|x0,y0|x1,y1 格式整合返回。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_SetAero(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetAero(p0);
}
MV_DUAL_METHOD(351, SetAero, w_SetAero, "设置桌面合成状态", "SetAero", "桌面合成兼容设置接口（Win10/11 默认开启，返回 1）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_FoobarSetTrans(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::string_view p2, double p3) {
    return me->get().FoobarSetTrans(p0, p1, p2, p3);
}
MV_DUAL_METHOD(352, FoobarSetTrans, w_FoobarSetTrans, "叠加层设置透明色", "FoobarSetTrans", "设置叠加层的色键透明颜色或恢复不透明。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("透明开关", "0 关闭透明，1 开启透明"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_EnablePicCache(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnablePicCache(p0);
}
MV_DUAL_METHOD(353, EnablePicCache, w_EnablePicCache, "开关图片内存缓存", "EnablePicCache", "控制是否缓存已加载的 BMP 图片模板（0 关闭并清空，1 开启）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_FaqIsPosted(edk::self<MvHandle> me) {
    return me->get().FaqIsPosted();
}
MV_DUAL_METHOD(354, FaqIsPosted, w_FaqIsPosted, "兼容查询提交状态", "FaqIsPosted", "兼容接口：旧版答题提交状态查询（本版返回 0）。")

static std::int32_t w_LoadPicByte(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::string_view p2) {
    return me->get().LoadPicByte(p0, p1, p2);
}
MV_DUAL_METHOD(355, LoadPicByte, w_LoadPicByte, "从内存注册命名图片", "LoadPicByte", "从内存 BMP 字节流解码并以自定义名称缓存供找图直接引用。", edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"), edk::arg("名称", "名称标识"))

static std::int32_t w_MiddleDown(edk::self<MvHandle> me) {
    return me->get().MiddleDown();
}
MV_DUAL_METHOD(356, MiddleDown, w_MiddleDown, "鼠标中键按下", "MiddleDown", "按下鼠标中键。")

static std::int32_t w_MiddleUp(edk::self<MvHandle> me) {
    return me->get().MiddleUp();
}
MV_DUAL_METHOD(357, MiddleUp, w_MiddleUp, "鼠标中键弹起", "MiddleUp", "弹起鼠标中键。")

static std::int32_t w_FaqCaptureString(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().FaqCaptureString(p0);
}
MV_DUAL_METHOD(358, FaqCaptureString, w_FaqCaptureString, "兼容采集文本题", "FaqCaptureString", "兼容接口：旧版文本答题采集（本版返回 0）。", edk::arg("文本", "字符串内容"))

static std::int32_t w_VirtualProtectEx(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4) {
    return me->get().VirtualProtectEx(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(359, VirtualProtectEx, w_VirtualProtectEx, "兼容修改内存保护", "VirtualProtectEx", "安全边界限制：不修改外部进程页保护属性（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"), edk::arg("类型", "模式或数据类型编号"), edk::arg("原保护属性", "原内存页保护标志"))

static std::int32_t w_SetMouseSpeed(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetMouseSpeed(p0);
}
MV_DUAL_METHOD(360, SetMouseSpeed, w_SetMouseSpeed, "设置系统鼠标速度", "SetMouseSpeed", "设置 Windows 控制面板鼠标移动灵敏度（1~20）。", edk::arg("鼠标速度", "系统鼠标速度值（1~20）"))

static std::int32_t w_GetMouseSpeed(edk::self<MvHandle> me) {
    return me->get().GetMouseSpeed();
}
MV_DUAL_METHOD(361, GetMouseSpeed, w_GetMouseSpeed, "取系统鼠标速度", "GetMouseSpeed", "获取当前 Windows 鼠标移动灵敏度值（1~20）。")

static std::int32_t w_EnableMouseAccuracy(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableMouseAccuracy(p0);
}
MV_DUAL_METHOD(362, EnableMouseAccuracy, w_EnableMouseAccuracy, "开关鼠标指针精确度", "EnableMouseAccuracy", "开启或关闭系统“提高指针精确度”加速选项。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_SetExcludeRegion(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SetExcludeRegion(p0, p1);
}
MV_DUAL_METHOD(363, SetExcludeRegion, w_SetExcludeRegion, "设置图色屏蔽区域", "SetExcludeRegion", "设置截屏后自动置黑屏蔽的矩形区域列表（格式 x1,y1,x2,y2|...）。", edk::arg("类型", "模式或数据类型编号"), edk::arg("配置信息", "描述或日志文本"))

static std::int32_t w_EnableShareDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableShareDict(p0);
}
MV_DUAL_METHOD(364, EnableShareDict, w_EnableShareDict, "开启全局共享字库", "EnableShareDict", "控制当前对象是否与其他对象共享进程级点阵字库槽位。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_DisableCloseDisplayAndSleep(edk::self<MvHandle> me) {
    return me->get().DisableCloseDisplayAndSleep();
}
MV_DUAL_METHOD(365, DisableCloseDisplayAndSleep, w_DisableCloseDisplayAndSleep, "禁止熄屏与休眠", "DisableCloseDisplayAndSleep", "阻止系统自动关闭显示器或进入休眠状态。")

static std::int32_t w_Int64ToInt32(edk::self<MvHandle> me, std::int64_t p0) {
    return me->get().Int64ToInt32(p0);
}
MV_DUAL_METHOD(366, Int64ToInt32, w_Int64ToInt32, "64位转32位整数", "Int64ToInt32", "截断提取 64 位长整数的低 32 位有符号整数值。", edk::arg("值", "数值或文本内容"))

static std::int32_t w_GetLocale(edk::self<MvHandle> me) {
    return me->get().GetLocale();
}
MV_DUAL_METHOD(367, GetLocale, w_GetLocale, "取系统区域ID", "GetLocale", "返回当前用户默认语言区域 LCID。")

static std::int32_t w_SetLocale(edk::self<MvHandle> me) {
    return me->get().SetLocale();
}
MV_DUAL_METHOD(368, SetLocale, w_SetLocale, "设置简体中文区域", "SetLocale", "将当前线程语言区域设置为简体中文（zh-CN）。")

static std::int32_t w_ReadDataToBin(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2) {
    return me->get().ReadDataToBin(p0, p1, p2);
}
MV_DUAL_METHOD(369, ReadDataToBin, w_ReadDataToBin, "只读内存到缓冲句柄", "ReadDataToBin", "按表达式地址只读进程字节流至内部缓冲并返回缓冲句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_WriteDataFromBin(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::int32_t p3) {
    return me->get().WriteDataFromBin(p0, p1, p2, p3);
}
MV_DUAL_METHOD(370, WriteDataFromBin, w_WriteDataFromBin, "兼容从缓冲写内存", "WriteDataFromBin", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("数据", "数据内容、缓冲地址或特征码"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_ReadDataAddrToBin(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2) {
    return me->get().ReadDataAddrToBin(p0, p1, p2);
}
MV_DUAL_METHOD(371, ReadDataAddrToBin, w_ReadDataAddrToBin, "按地址只读到缓冲句柄", "ReadDataAddrToBin", "按 64 位数值地址只读进程字节流至内部缓冲并返回句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_WriteDataAddrFromBin(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().WriteDataAddrFromBin(p0, p1, p2, p3);
}
MV_DUAL_METHOD(372, WriteDataAddrFromBin, w_WriteDataAddrFromBin, "兼容按地址从缓冲写", "WriteDataAddrFromBin", "安全边界限制：不修改外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("数据", "数据内容、缓冲地址或特征码"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_SetParam64ToPointer(edk::self<MvHandle> me) {
    return me->get().SetParam64ToPointer();
}
MV_DUAL_METHOD(373, SetParam64ToPointer, w_SetParam64ToPointer, "设置64位参数模式", "SetParam64ToPointer", "声明 64 位地址参数兼容模式（返回 1）。")

static std::int32_t w_GetDPI(edk::self<MvHandle> me) {
    return me->get().GetDPI();
}
MV_DUAL_METHOD(374, GetDPI, w_GetDPI, "取屏幕DPI缩放", "GetDPI", "返回主显示器水平方向逻辑像素 DPI 值（标准 100% 为 96）。")

static std::int32_t w_SetDisplayRefreshDelay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetDisplayRefreshDelay(p0);
}
MV_DUAL_METHOD(375, SetDisplayRefreshDelay, w_SetDisplayRefreshDelay, "设置画面刷新间隔", "SetDisplayRefreshDelay", "设置画面刷新节流间隔毫秒数。", edk::arg("时长", "时间参数"))

static std::int32_t w_IsFolderExist(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().IsFolderExist(p0);
}
MV_DUAL_METHOD(376, IsFolderExist, w_IsFolderExist, "判断目录是否存在", "IsFolderExist", "检查指定路径目录是否存在（存在返回 1）。", edk::arg("目录路径", "文件夹路径"))

static std::int32_t w_GetCpuType(edk::self<MvHandle> me) {
    return me->get().GetCpuType();
}
MV_DUAL_METHOD(377, GetCpuType, w_GetCpuType, "取CPU厂商类型", "GetCpuType", "识别处理器厂商（0=Intel，1=AMD，2=其他）。")

static std::int32_t w_ReleaseRef(edk::self<MvHandle> me) {
    return me->get().ReleaseRef();
}
MV_DUAL_METHOD(378, ReleaseRef, w_ReleaseRef, "释放内部引用计数", "ReleaseRef", "兼容接口：释放对象内部辅助引用（返回 1）。")

static std::int32_t w_SetExitThread(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetExitThread(p0);
}
MV_DUAL_METHOD(379, SetExitThread, w_SetExitThread, "设置线程退出模式", "SetExitThread", "兼容接口：线程退出通知开关（本版返回 0）。", edk::arg("模式", "操作模式编号"))

static std::int32_t w_GetFps(edk::self<MvHandle> me) {
    return me->get().GetFps();
}
MV_DUAL_METHOD(380, GetFps, w_GetFps, "取实时截屏帧率", "GetFps", "返回当前对象最近一秒的实际截屏帧率 FPS。")

static std::string w_VirtualQueryEx(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2) {
    return me->get().VirtualQueryEx(p0, p1, p2);
}
MV_DUAL_METHOD(381, VirtualQueryEx, w_VirtualQueryEx, "查询内存页属性", "VirtualQueryEx", "只读查询目标进程指定地址所属虚拟内存页的基址、大小与保护属性。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("结构缓冲", "查询辅助参数"))

static std::int64_t w_AsmCallEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::string_view p2) {
    return me->get().AsmCallEx(p0, p1, p2);
}
MV_DUAL_METHOD(382, AsmCallEx, w_AsmCallEx, "兼容扩展远程汇编", "AsmCallEx", "安全边界限制：不支持远程代码注入执行（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("模式", "操作模式编号"), edk::arg("基地址", "模块或代码基地址"))

static std::int64_t w_GetRemoteApiAddress(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::string_view p2) {
    return me->get().GetRemoteApiAddress(p0, p1, p2);
}
MV_DUAL_METHOD(383, GetRemoteApiAddress, w_GetRemoteApiAddress, "兼容取远程API地址", "GetRemoteApiAddress", "安全边界限制：不解析远程注入函数地址（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("基地址", "模块或代码基地址"), edk::arg("函数名", "导出函数名称"))

static std::string w_ExecuteCmd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::int32_t p2) {
    return me->get().ExecuteCmd(p0, p1, p2);
}
MV_DUAL_METHOD(384, ExecuteCmd, w_ExecuteCmd, "执行命令行并取输出", "ExecuteCmd", "在后台静默执行 cmd 命令并捕获其标准输出文本（支持超时）。", edk::arg("命令", "命令行或指令字符串"), edk::arg("工作目录", "命令执行工作目录（可为空）"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::int32_t w_SpeedNormalGraphic(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SpeedNormalGraphic(p0);
}
MV_DUAL_METHOD(385, SpeedNormalGraphic, w_SpeedNormalGraphic, "兼容加速图形模式", "SpeedNormalGraphic", "兼容接口：本版已内建 SSE2 硬件加速（安全返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_UnLoadDriver(edk::self<MvHandle> me) {
    return me->get().UnLoadDriver();
}
MV_DUAL_METHOD(386, UnLoadDriver, w_UnLoadDriver, "兼容卸载驱动", "UnLoadDriver", "安全边界限制：本版不加载任何内核驱动（返回 0）。")

static std::int32_t w_GetOsBuildNumber(edk::self<MvHandle> me) {
    return me->get().GetOsBuildNumber();
}
MV_DUAL_METHOD(387, GetOsBuildNumber, w_GetOsBuildNumber, "取系统内部版本号", "GetOsBuildNumber", "获取 Windows 操作系统的 Build 内部构建号。")

static std::int32_t w_HackSpeed(edk::self<MvHandle> me, double p0) {
    return me->get().HackSpeed(p0);
}
MV_DUAL_METHOD(388, HackSpeed, w_HackSpeed, "兼容进程变速", "HackSpeed", "安全边界限制：不支持篡改目标进程时钟变速（本版返回 0）。", edk::arg("倍率", "兼容占位参数"))

static std::string w_GetRealPath(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetRealPath(p0);
}
MV_DUAL_METHOD(389, GetRealPath, w_GetRealPath, "取真实文件路径", "GetRealPath", "返回路径规范化字符串。", edk::arg("路径", "目录或文件路径"))

static std::int32_t w_ShowTaskBarIcon(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().ShowTaskBarIcon(p0, p1);
}
MV_DUAL_METHOD(390, ShowTaskBarIcon, w_ShowTaskBarIcon, "控窗口任务栏图标", "ShowTaskBarIcon", "控制指定窗口是否在系统任务栏中显示图标（0 隐藏，1 显示）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("显示开关", "0 隐藏，1 显示"))

static std::int32_t w_AsmSetTimeout(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().AsmSetTimeout(p0, p1);
}
MV_DUAL_METHOD(391, AsmSetTimeout, w_AsmSetTimeout, "兼容设汇编超时", "AsmSetTimeout", "安全边界限制：不支持远程汇编执行（本版返回 0）。", edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"), edk::arg("附加参数", "附加参数"))

static std::string w_DmGuardParams(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().DmGuardParams(p0, p1, p2);
}
MV_DUAL_METHOD(392, DmGuardParams, w_DmGuardParams, "兼容驱动防护参数", "DmGuardParams", "安全边界限制：本版不加载内核防护驱动（返回空文本）。", edk::arg("命令", "命令行或指令字符串"), edk::arg("子命令", "子命令参数"), edk::arg("附加参数", "附加参数"))

static std::int32_t w_GetModuleSize(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().GetModuleSize(p0, p1);
}
MV_DUAL_METHOD(393, GetModuleSize, w_GetModuleSize, "取进程模块大小", "GetModuleSize", "获取指定窗口或进程内目标模块占用的映像字节大小。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("模块名", "进程内模块文件名（如 kernel32.dll）"))

static std::int32_t w_IsSurrpotVt(edk::self<MvHandle> me) {
    return me->get().IsSurrpotVt();
}
MV_DUAL_METHOD(394, IsSurrpotVt, w_IsSurrpotVt, "检测硬件虚拟化支持", "IsSurrpotVt", "检测 CPU 是否支持 Intel VT-x 或 AMD-V 硬件虚拟化指令。")

static std::string w_GetDiskModel(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetDiskModel(p0);
}
MV_DUAL_METHOD(395, GetDiskModel, w_GetDiskModel, "取磁盘型号", "GetDiskModel", "返回系统磁盘设备型号描述字符串。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_GetDiskReversion(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetDiskReversion(p0);
}
MV_DUAL_METHOD(396, GetDiskReversion, w_GetDiskReversion, "取磁盘固件版本", "GetDiskReversion", "返回系统磁盘固件版本字符串。", edk::arg("索引", "从 0 开始的索引编号"))

static std::int32_t w_EnableFindPicMultithread(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableFindPicMultithread(p0);
}
MV_DUAL_METHOD(397, EnableFindPicMultithread, w_EnableFindPicMultithread, "开关多线程找图", "EnableFindPicMultithread", "启用或关闭多模板找图时的多线程并行加速（0 关闭，1 开启）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_GetCpuUsage(edk::self<MvHandle> me) {
    return me->get().GetCpuUsage();
}
MV_DUAL_METHOD(398, GetCpuUsage, w_GetCpuUsage, "取CPU占用率", "GetCpuUsage", "采样计算系统当前 CPU 总体使用百分比（0~100）。")

static std::int32_t w_GetMemoryUsage(edk::self<MvHandle> me) {
    return me->get().GetMemoryUsage();
}
MV_DUAL_METHOD(399, GetMemoryUsage, w_GetMemoryUsage, "取内存占用率", "GetMemoryUsage", "获取系统当前物理内存使用百分比（0~100）。")

static std::string w_Hex32(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().Hex32(p0);
}
MV_DUAL_METHOD(400, Hex32, w_Hex32, "32位转大写十六进制", "Hex32", "将 32 位整数转换为无前导零的大写十六进制字符串。", edk::arg("值", "数值或文本内容"))

static std::string w_Hex64(edk::self<MvHandle> me, std::int64_t p0) {
    return me->get().Hex64(p0);
}
MV_DUAL_METHOD(401, Hex64, w_Hex64, "64位转大写十六进制", "Hex64", "将 64 位长整数转换为无前导零的大写十六进制字符串。", edk::arg("值", "数值或文本内容"))

static std::int32_t w_GetWindowThreadId(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetWindowThreadId(p0);
}
MV_DUAL_METHOD(402, GetWindowThreadId, w_GetWindowThreadId, "取窗口线程ID", "GetWindowThreadId", "返回创建指定窗口的线程 TID。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_DmGuardExtract(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().DmGuardExtract(p0, p1);
}
MV_DUAL_METHOD(403, DmGuardExtract, w_DmGuardExtract, "兼容释放防护模块", "DmGuardExtract", "安全边界限制：本版不含内核驱动模块（返回 0）。", edk::arg("类型", "模式或数据类型编号"), edk::arg("路径", "目录或文件路径"))

static std::int32_t w_DmGuardLoadCustom(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().DmGuardLoadCustom(p0, p1);
}
MV_DUAL_METHOD(404, DmGuardLoadCustom, w_DmGuardLoadCustom, "兼容加载自定防护", "DmGuardLoadCustom", "安全边界限制：本版不支持加载内核驱动（返回 0）。", edk::arg("类型", "模式或数据类型编号"), edk::arg("路径", "目录或文件路径"))

static std::int32_t w_SetShowAsmErrorMsg(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetShowAsmErrorMsg(p0);
}
MV_DUAL_METHOD(405, SetShowAsmErrorMsg, w_SetShowAsmErrorMsg, "兼容设汇编错误提示", "SetShowAsmErrorMsg", "安全边界限制：不支持远程汇编执行（本版返回 0）。", edk::arg("显示开关", "0 关闭，1 开启"))

static std::string w_GetSystemInfo(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().GetSystemInfo(p0, p1);
}
MV_DUAL_METHOD(406, GetSystemInfo, w_GetSystemInfo, "取系统硬件信息", "GetSystemInfo", "按类别（disk/mac/cpu/name）获取系统环境信息文本。", edk::arg("类型", "模式或数据类型编号"), edk::arg("method", "method"))

static std::int32_t w_SetFindPicMultithreadCount(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetFindPicMultithreadCount(p0);
}
MV_DUAL_METHOD(407, SetFindPicMultithreadCount, w_SetFindPicMultithreadCount, "设置找图最大线程数", "SetFindPicMultithreadCount", "设置多线程并行找图时允许使用的最大工作线程数量。", edk::arg("数量", "数量阈值或线程数"))

static std::int32_t w_FindPicSim(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindPicSim(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(408, FindPicSim, w_FindPicSim, "相似度找图", "FindPicSim", "按像素命中百分比（0~100）和偏色容差执行容错找图（SSE2 加速）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindPicSimEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FindPicSimEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(409, FindPicSimEx, w_FindPicSimEx, "相似度找图全部", "FindPicSimEx", "按像素命中百分比查找全部匹配位置，返回 序号,相似度,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_FindPicSimMem(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindPicSimMem(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(410, FindPicSimMem, w_FindPicSimMem, "内存相似度找图", "FindPicSimMem", "对内存 BMP 数据执行按像素命中百分比容错找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindPicSimMemEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FindPicSimMemEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(411, FindPicSimMemEx, w_FindPicSimMemEx, "内存相似度找图全部", "FindPicSimMemEx", "对内存 BMP 数据查找全部相似度匹配位置，返回 序号,相似度,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindPicSimE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FindPicSimE(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(412, FindPicSimE, w_FindPicSimE, "相似度找图简版", "FindPicSimE", "相似度找图并返回 序号|x|y（未找到返回 -1|-1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindPicSimMemE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FindPicSimMemE(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(413, FindPicSimMemE, w_FindPicSimMemE, "内存相似度找图简版", "FindPicSimMemE", "内存相似度找图并返回 序号|x|y。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_SetInputDm(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().SetInputDm(p0, p1, p2);
}
MV_DUAL_METHOD(414, SetInputDm, w_SetInputDm, "设置关联输入对象", "SetInputDm", "配置辅助输入对象坐标偏移参数。", edk::arg("输入对象ID", "关联输入对象标识"), edk::arg("水平偏移", "相对水平偏移量"), edk::arg("垂直偏移", "相对垂直偏移量"))

static std::int32_t w_SetFindPicMultithreadLimit(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetFindPicMultithreadLimit(p0);
}
MV_DUAL_METHOD(415, SetFindPicMultithreadLimit, w_SetFindPicMultithreadLimit, "设置多线程找图阈值", "SetFindPicMultithreadLimit", "设置触发多线程并行找图所需的最小模板图片数量。", edk::arg("阈值", "最小数量阈值"))

static std::int32_t w_LoadAi(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().LoadAi(p0);
}
MV_DUAL_METHOD(416, LoadAi, w_LoadAi, "加载AI推理模块", "LoadAi", "指定并校验本地 AI/ONNX 模型推理后端文件路径。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_LoadAiMemory(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().LoadAiMemory(p0, p1);
}
MV_DUAL_METHOD(417, LoadAiMemory, w_LoadAiMemory, "从内存加载AI模块", "LoadAiMemory", "从内存缓冲注册 AI 推理模块。", edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"))

static std::int32_t w_AiYoloFreeModel(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().AiYoloFreeModel(p0);
}
MV_DUAL_METHOD(418, AiYoloFreeModel, w_AiYoloFreeModel, "释放YOLO模型槽", "AiYoloFreeModel", "卸载并释放指定索引槽位（0~19）的 YOLO 模型资源。", edk::arg("索引", "从 0 开始的索引编号"))

static std::int32_t w_AiYoloSetVersion(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().AiYoloSetVersion(p0);
}
MV_DUAL_METHOD(419, AiYoloSetVersion, w_AiYoloSetVersion, "设置YOLO模型版本", "AiYoloSetVersion", "配置后续加载的 YOLO 模型架构版本标识（如 v5-7.0 / v8）。", edk::arg("版本", "版本标识文本"))

static std::int32_t w_AiYoloSetModel(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().AiYoloSetModel(p0, p1, p2);
}
MV_DUAL_METHOD(420, AiYoloSetModel, w_AiYoloSetModel, "加载YOLO模型文件", "AiYoloSetModel", "从磁盘加载 YOLO 模型文件到指定槽位（支持加密模型自动解密）。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_AiYoloSetModelMemory(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3) {
    return me->get().AiYoloSetModelMemory(p0, p1, p2, p3);
}
MV_DUAL_METHOD(421, AiYoloSetModelMemory, w_AiYoloSetModelMemory, "从内存加载YOLO模型", "AiYoloSetModelMemory", "从内存字节流加载 YOLO 模型到指定槽位。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_AiYoloUseModel(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().AiYoloUseModel(p0);
}
MV_DUAL_METHOD(422, AiYoloUseModel, w_AiYoloUseModel, "切换当前YOLO模型", "AiYoloUseModel", "选择后续目标检测使用的已加载 YOLO 模型槽位编号。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_AiYoloDetectObjects(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5) {
    return me->get().AiYoloDetectObjects(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(423, AiYoloDetectObjects, w_AiYoloDetectObjects, "YOLO检测目标", "AiYoloDetectObjects", "对指定区域执行 YOLO 目标检测，返回 类别,置信度,x,y,w,h|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"))

static std::int32_t w_AiYoloDetectObjectsToDataBmp(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5, edk::byref<std::int32_t> p6, edk::byref<std::int32_t> p7, std::int32_t p8) {
    std::int32_t v6 = p6.get();
    std::int32_t v7 = p7.get();
    auto r = me->get().AiYoloDetectObjectsToDataBmp(p0, p1, p2, p3, p4, p5, v6, v7, p8);
    p6.set(v6);
    p7.set(v7);
    return r;
}
MV_DUAL_METHOD(424, AiYoloDetectObjectsToDataBmp, w_AiYoloDetectObjectsToDataBmp, "YOLO检测输出BMP缓冲", "AiYoloDetectObjectsToDataBmp", "执行 YOLO 检测并将检测框绘制到 24 位 BMP 内存缓冲中返回。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"), edk::arg("数据", "输出参数：数据内容、缓冲地址或特征码"), edk::arg("大小", "输出参数：数据字节长度"), edk::arg("模式", "操作模式编号"))

static std::int32_t w_AiYoloDetectObjectsToFile(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5, std::string_view p6, std::int32_t p7) {
    return me->get().AiYoloDetectObjectsToFile(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(425, AiYoloDetectObjectsToFile, w_AiYoloDetectObjectsToFile, "YOLO检测保存标注图", "AiYoloDetectObjectsToFile", "执行 YOLO 检测并将带标注框的结果图保存为本地 BMP 文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"), edk::arg("文件路径", "本地文件路径"), edk::arg("模式", "操作模式编号"))

static std::string w_AiYoloSortsObjects(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().AiYoloSortsObjects(p0, p1);
}
MV_DUAL_METHOD(426, AiYoloSortsObjects, w_AiYoloSortsObjects, "YOLO结果按行排序", "AiYoloSortsObjects", "按指定行高阈值将 YOLO 检测结果按从上到下、从左到右阅读顺序排序。", edk::arg("检测结果串", "YOLO 检测返回的 类别,置信度,x,y,w,h|..."), edk::arg("高度", "高度（像素）"))

static std::string w_AiYoloObjectsToString(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().AiYoloObjectsToString(p0);
}
MV_DUAL_METHOD(427, AiYoloObjectsToString, w_AiYoloObjectsToString, "YOLO结果提取文本", "AiYoloObjectsToString", "顺序拼接 YOLO 检测结果串中每个目标的类别标签文本。", edk::arg("检测结果串", "YOLO 检测返回的 类别,置信度,x,y,w,h|..."))

static std::int32_t w_TerminateProcessTree(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().TerminateProcessTree(p0);
}
MV_DUAL_METHOD(428, TerminateProcessTree, w_TerminateProcessTree, "结束进程树", "TerminateProcessTree", "递归终止指定 PID 及其全部子进程。", edk::arg("进程ID", "目标进程 PID"))

static std::int32_t w_AiFindPic(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().AiFindPic(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(429, AiFindPic, w_AiFindPic, "智能容错找图", "AiFindPic", "基于像素命中率与偏色容错的高鲁棒性智能找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_AiFindPicEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().AiFindPicEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(430, AiFindPicEx, w_AiFindPicEx, "智能容错找图全部", "AiFindPicEx", "智能找图并返回全部匹配位置及置信度。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_AiFindPicMem(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().AiFindPicMem(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(431, AiFindPicMem, w_AiFindPicMem, "内存智能容错找图", "AiFindPicMem", "对内存 BMP 数据执行高鲁棒性智能找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_AiFindPicMemEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().AiFindPicMemEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(432, AiFindPicMemEx, w_AiFindPicMemEx, "内存智能找图全部", "AiFindPicMemEx", "对内存 BMP 数据执行智能找图并返回全部匹配位置。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_AiEnableFindPicWindow(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().AiEnableFindPicWindow(p0);
}
MV_DUAL_METHOD(433, AiEnableFindPicWindow, w_AiEnableFindPicWindow, "开关智能找图调试窗", "AiEnableFindPicWindow", "控制智能找图可视化调试预览开关（0 关闭，1 开启）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_SetSendStringDelay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetSendStringDelay(p0);
}
MV_DUAL_METHOD(434, SetSendStringDelay, w_SetSendStringDelay, "设置发送文本间隔", "SetSendStringDelay", "设置发送字符串时逐字符之间的延迟毫秒数。", edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_SetAsmHwndAsProcessId(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetAsmHwndAsProcessId(p0);
}
MV_DUAL_METHOD(435, SetAsmHwndAsProcessId, w_SetAsmHwndAsProcessId, "兼容设汇编句柄模式", "SetAsmHwndAsProcessId", "安全边界限制：不支持远程汇编执行（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_SetReadDataMemoryData(edk::self<MvHandle> me, std::int64_t p0, std::int32_t p1) {
    return me->get().SetReadDataMemoryData(p0, p1);
}
MV_DUAL_METHOD(436, SetReadDataMemoryData, w_SetReadDataMemoryData, "配置内存数据源缓冲", "SetReadDataMemoryData", "配置只读内存数据辅助缓存地址与长度。", edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("长度", "读取或写入字节长度"))

// 模型识图（ModelVision）槽位 883..903
static std::int32_t wm_LoadAi(edk::self<ModelHandle> me, std::string_view p0) {
    return me->get().LoadAi(p0);
}
MV_AI_METHOD(883, LoadAi, wm_LoadAi, "加载AI引擎", "LoadAi", "加载本地 AI/ONNX 推理模块路径。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t wm_LoadAiMemory(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().LoadAiMemory(p0, p1);
}
MV_AI_METHOD(884, LoadAiMemory, wm_LoadAiMemory, "从内存加载AI引擎", "LoadAiMemory", "从内存缓冲注册 AI 推理模块。", edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"))

static std::int32_t wm_AiYoloSetVersion(edk::self<ModelHandle> me, std::string_view p0) {
    return me->get().AiYoloSetVersion(p0);
}
MV_AI_METHOD(885, AiYoloSetVersion, wm_AiYoloSetVersion, "设置YOLO版本", "AiYoloSetVersion", "配置 YOLO 模型架构版本（如 v5-7.0 / v8）。", edk::arg("版本", "版本标识文本"))

static std::int32_t wm_AiYoloSetModel(edk::self<ModelHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().AiYoloSetModel(p0, p1, p2);
}
MV_AI_METHOD(886, AiYoloSetModel, wm_AiYoloSetModel, "加载YOLO模型", "AiYoloSetModel", "从文件加载 YOLO 模型到指定槽位（0~19）。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t wm_AiYoloSetModelMemory(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3) {
    return me->get().AiYoloSetModelMemory(p0, p1, p2, p3);
}
MV_AI_METHOD(887, AiYoloSetModelMemory, wm_AiYoloSetModelMemory, "从内存加载YOLO模型", "AiYoloSetModelMemory", "从内存字节流加载 YOLO 模型到指定槽位。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t wm_AiYoloUseModel(edk::self<ModelHandle> me, std::int32_t p0) {
    return me->get().AiYoloUseModel(p0);
}
MV_AI_METHOD(888, AiYoloUseModel, wm_AiYoloUseModel, "切换YOLO模型", "AiYoloUseModel", "选择当前推理使用的已加载 YOLO 模型槽位。", edk::arg("索引", "从 0 开始的索引编号"))

static std::int32_t wm_AiYoloFreeModel(edk::self<ModelHandle> me, std::int32_t p0) {
    return me->get().AiYoloFreeModel(p0);
}
MV_AI_METHOD(889, AiYoloFreeModel, wm_AiYoloFreeModel, "释放YOLO模型", "AiYoloFreeModel", "释放指定槽位的 YOLO 模型资源。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string wm_AiYoloDetectObjects(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5) {
    return me->get().AiYoloDetectObjects(p0, p1, p2, p3, p4, p5);
}
MV_AI_METHOD(890, AiYoloDetectObjects, wm_AiYoloDetectObjects, "检测目标", "AiYoloDetectObjects", "对指定区域执行 YOLO 目标检测，返回 类别,置信度,x,y,w,h|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"))

static std::int32_t wm_AiYoloDetectObjectsToDataBmp(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5, edk::byref<std::int32_t> p6, edk::byref<std::int32_t> p7, std::int32_t p8) {
    std::int32_t v6 = p6.get();
    std::int32_t v7 = p7.get();
    auto r = me->get().AiYoloDetectObjectsToDataBmp(p0, p1, p2, p3, p4, p5, v6, v7, p8);
    p6.set(v6);
    p7.set(v7);
    return r;
}
MV_AI_METHOD(891, AiYoloDetectObjectsToDataBmp, wm_AiYoloDetectObjectsToDataBmp, "检测并输出BMP缓冲", "AiYoloDetectObjectsToDataBmp", "执行 YOLO 检测并将结果框绘制到 24 位 BMP 内存缓冲。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"), edk::arg("数据", "输出参数：数据内容、缓冲地址或特征码"), edk::arg("大小", "输出参数：数据字节长度"), edk::arg("模式", "操作模式编号"))

static std::int32_t wm_AiYoloDetectObjectsToFile(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, double p4, double p5, std::string_view p6, std::int32_t p7) {
    return me->get().AiYoloDetectObjectsToFile(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_AI_METHOD(892, AiYoloDetectObjectsToFile, wm_AiYoloDetectObjectsToFile, "检测并保存标注图", "AiYoloDetectObjectsToFile", "执行 YOLO 检测并将结果标注图保存为 BMP 文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("置信度阈值", "最低置信度阈值（0.0~1.0）"), edk::arg("IOU阈值", "非极大值抑制交并比阈值（0.0~1.0）"), edk::arg("文件路径", "本地文件路径"), edk::arg("模式", "操作模式编号"))

static std::string wm_AiYoloSortsObjects(edk::self<ModelHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().AiYoloSortsObjects(p0, p1);
}
MV_AI_METHOD(893, AiYoloSortsObjects, wm_AiYoloSortsObjects, "结果按行排序", "AiYoloSortsObjects", "按行高阈值将检测结果按阅读顺序（从上到下、从左到右）排序。", edk::arg("检测结果串", "YOLO 检测返回的 类别,置信度,x,y,w,h|..."), edk::arg("高度", "高度（像素）"))

static std::string wm_AiYoloObjectsToString(edk::self<ModelHandle> me, std::string_view p0) {
    return me->get().AiYoloObjectsToString(p0);
}
MV_AI_METHOD(894, AiYoloObjectsToString, wm_AiYoloObjectsToString, "结果提取标签文本", "AiYoloObjectsToString", "按顺序拼接检测结果串中各目标的类别标签文本。", edk::arg("检测结果串", "YOLO 检测返回的 类别,置信度,x,y,w,h|..."))

static std::int32_t wm_AiFindPic(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().AiFindPic(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_AI_METHOD(895, AiFindPic, wm_AiFindPic, "智能找图", "AiFindPic", "基于像素命中率与偏色容错的高鲁棒性智能找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string wm_AiFindPicEx(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().AiFindPicEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_AI_METHOD(896, AiFindPicEx, wm_AiFindPicEx, "智能找图全部", "AiFindPicEx", "智能找图并返回全部命中位置及置信度。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t wm_AiFindPicMem(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().AiFindPicMem(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_AI_METHOD(897, AiFindPicMem, wm_AiFindPicMem, "内存智能找图", "AiFindPicMem", "对内存 BMP 数据执行高鲁棒性智能找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string wm_AiFindPicMemEx(edk::self<ModelHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().AiFindPicMemEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_AI_METHOD(898, AiFindPicMemEx, wm_AiFindPicMemEx, "内存智能找图全部", "AiFindPicMemEx", "对内存 BMP 数据执行智能找图并返回全部命中位置。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t wm_AiEnableFindPicWindow(edk::self<ModelHandle> me, std::int32_t p0) {
    return me->get().AiEnableFindPicWindow(p0);
}
MV_AI_METHOD(899, AiEnableFindPicWindow, wm_AiEnableFindPicWindow, "开关调试预览窗", "AiEnableFindPicWindow", "控制智能找图调试预览开关。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t wm_SetPath(edk::self<ModelHandle> me, std::string_view p0) {
    return me->get().SetPath(p0);
}
MV_AI_METHOD(900, SetPath, wm_SetPath, "设置工作目录", "SetPath", "设置模型文件与图片相对路径的默认工作目录。", edk::arg("路径", "目录或文件路径"))

static std::int32_t wm_SetDisplayInput(edk::self<ModelHandle> me, std::string_view p0) {
    return me->get().SetDisplayInput(p0);
}
MV_AI_METHOD(901, SetDisplayInput, wm_SetDisplayInput, "设置输入图源", "SetDisplayInput", "切换输入画面来源：screen、pic:路径 或 mem:地址,长度。", edk::arg("模式", "操作模式编号"))

static std::int32_t wm_BindWindow(edk::self<ModelHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::string_view p3, std::int32_t p4) {
    return me->get().BindWindow(p0, p1, p2, p3, p4);
}
MV_AI_METHOD(902, BindWindow, wm_BindWindow, "绑定目标窗口", "BindWindow", "以安全非注入方式绑定目标窗口供模型推理截屏。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("显示模式", "截屏方式：normal / gdi / gdi2 / dx"), edk::arg("鼠标模式", "鼠标方式：normal / windows"), edk::arg("键盘模式", "键盘方式：normal / windows"), edk::arg("模式", "操作模式编号"))

static std::int32_t wm_UnBindWindow(edk::self<ModelHandle> me) {
    return me->get().UnBindWindow();
}
MV_AI_METHOD(903, UnBindWindow, wm_UnBindWindow, "解绑目标窗口", "UnBindWindow", "解除当前模型识图对象的窗口绑定。")

