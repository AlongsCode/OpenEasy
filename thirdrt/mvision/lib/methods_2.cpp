// EDK v2 方法绑定（220..329）
#include "common.hpp"

using mv_lib::MvHandle;

static std::string w_FindNearestPos(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().FindNearestPos(p0, p1, p2, p3);
}
MV_DUAL_METHOD(220, FindNearestPos, w_FindNearestPos, "查找最近坐标", "FindNearestPos", "从坐标结果串中选出距离参考点 (x,y) 最近的条目。", edk::arg("坐标结果串", "待处理的坐标结果字符串"), edk::arg("类型", "模式或数据类型编号"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_SortPosDistance(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().SortPosDistance(p0, p1, p2, p3);
}
MV_DUAL_METHOD(221, SortPosDistance, w_SortPosDistance, "按距离排序坐标", "SortPosDistance", "按到参考点 (x,y) 的欧氏距离（或按 X/Y 轴）对坐标结果串排序。", edk::arg("坐标结果串", "待处理的坐标结果字符串"), edk::arg("类型", "模式或数据类型编号"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::int32_t w_FindPicMem(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindPicMem(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(222, FindPicMem, w_FindPicMem, "内存找图", "FindPicMem", "直接从内存中的 BMP 数据块（地址,长度）执行区域找图。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindPicMemEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindPicMemEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(223, FindPicMemEx, w_FindPicMemEx, "内存找图全部", "FindPicMemEx", "从内存 BMP 数据块查找全部匹配位置，返回 序号,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindPicMemE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindPicMemE(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(224, FindPicMemE, w_FindPicMemE, "内存找图简版", "FindPicMemE", "从内存 BMP 数据块找图并返回 序号|x|y。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_AppendPicAddr(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2) {
    return me->get().AppendPicAddr(p0, p1, p2);
}
MV_DUAL_METHOD(225, AppendPicAddr, w_AppendPicAddr, "拼接内存图片地址", "AppendPicAddr", "将内存图片的地址与长度追加拼接为标准 pic_info 字符串。", edk::arg("内存图片串", "格式：地址,长度|地址,长度"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"))

static std::int32_t w_WriteFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().WriteFile(p0, p1);
}
MV_DUAL_METHOD(226, WriteFile, w_WriteFile, "追加写入文本文件", "WriteFile", "向指定文件末尾追加写入文本内容（文件不存在则创建）。", edk::arg("文件路径", "本地文件路径"), edk::arg("内容", "待写入的文本内容"))

static std::int32_t w_Stop(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().Stop(p0);
}
MV_DUAL_METHOD(227, Stop, w_Stop, "停止音频播放", "Stop", "停止并关闭指定播放句柄对应的音频流。", edk::arg("标识", "句柄或标识符"))

static std::int32_t w_SetDictMem(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().SetDictMem(p0, p1, p2);
}
MV_DUAL_METHOD(228, SetDictMem, w_SetDictMem, "从内存加载字库", "SetDictMem", "直接从内存缓冲加载点阵字库到指定槽位。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"))

static std::string w_GetNetTimeSafe(edk::self<MvHandle> me) {
    return me->get().GetNetTimeSafe();
}
MV_DUAL_METHOD(229, GetNetTimeSafe, w_GetNetTimeSafe, "取安全时间文本", "GetNetTimeSafe", "返回标准格式时间字符串。")

static std::int32_t w_ForceUnBindWindow(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().ForceUnBindWindow(p0);
}
MV_DUAL_METHOD(230, ForceUnBindWindow, w_ForceUnBindWindow, "强制解绑窗口", "ForceUnBindWindow", "强制解除指定窗口的当前绑定状态。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::string w_ReadIniPwd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2, std::string_view p3) {
    return me->get().ReadIniPwd(p0, p1, p2, p3);
}
MV_DUAL_METHOD(231, ReadIniPwd, w_ReadIniPwd, "读加密INI配置", "ReadIniPwd", "使用密码解密并读取加密 INI 文件的指定键值。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_WriteIniPwd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2, std::string_view p3, std::string_view p4) {
    return me->get().WriteIniPwd(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(232, WriteIniPwd, w_WriteIniPwd, "写加密INI配置", "WriteIniPwd", "写入配置并以指定密码重新加密保存 INI 文件。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("值", "数值或文本内容"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_DecodeFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().DecodeFile(p0, p1);
}
MV_DUAL_METHOD(233, DecodeFile, w_DecodeFile, "解密资源文件", "DecodeFile", "使用指定密码将加密资源文件原地还原为明文。", edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_KeyDownChar(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().KeyDownChar(p0);
}
MV_DUAL_METHOD(234, KeyDownChar, w_KeyDownChar, "按名称按下键", "KeyDownChar", "按按键名称（如 a/enter/f1/ctrl）按下对应按键。", edk::arg("按键文本", "按键名或待输入字符串"))

static std::int32_t w_KeyUpChar(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().KeyUpChar(p0);
}
MV_DUAL_METHOD(235, KeyUpChar, w_KeyUpChar, "按名称弹起键", "KeyUpChar", "按按键名称弹起对应按键。", edk::arg("按键文本", "按键名或待输入字符串"))

static std::int32_t w_KeyPressChar(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().KeyPressChar(p0);
}
MV_DUAL_METHOD(236, KeyPressChar, w_KeyPressChar, "按名称点击键", "KeyPressChar", "按按键名称按下并弹起对应按键。", edk::arg("按键文本", "按键名或待输入字符串"))

static std::int32_t w_KeyPressStr(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().KeyPressStr(p0, p1);
}
MV_DUAL_METHOD(237, KeyPressStr, w_KeyPressStr, "按键输入字符串", "KeyPressStr", "逐字符模拟键盘敲击输入 ASCII 字符串。", edk::arg("按键文本", "按键名或待输入字符串"), edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_EnableKeypadPatch(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableKeypadPatch(p0);
}
MV_DUAL_METHOD(238, EnableKeypadPatch, w_EnableKeypadPatch, "兼容键盘补丁", "EnableKeypadPatch", "兼容接口：旧版驱动键盘补丁（本版安全空操作返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_EnableKeypadSync(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().EnableKeypadSync(p0, p1);
}
MV_DUAL_METHOD(239, EnableKeypadSync, w_EnableKeypadSync, "兼容键盘同步", "EnableKeypadSync", "兼容接口：旧版后台键盘同步开关（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::int32_t w_EnableMouseSync(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().EnableMouseSync(p0, p1);
}
MV_DUAL_METHOD(240, EnableMouseSync, w_EnableMouseSync, "兼容鼠标同步", "EnableMouseSync", "兼容接口：旧版后台鼠标同步开关（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::int32_t w_DmGuard(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().DmGuard(p0, p1);
}
MV_DUAL_METHOD(241, DmGuard, w_DmGuard, "兼容驱动防护", "DmGuard", "安全边界限制：不加载内核隐藏驱动（本版安全空操作返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"), edk::arg("类型", "模式或数据类型编号"))

static std::int32_t w_FaqCaptureFromFile(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::int32_t p5) {
    return me->get().FaqCaptureFromFile(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(242, FaqCaptureFromFile, w_FaqCaptureFromFile, "兼容从文件采集", "FaqCaptureFromFile", "兼容接口：旧版答题文件采集（本版返回 0）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文件路径", "本地文件路径"), edk::arg("质量", "图片压缩质量（1~100）"))

static std::string w_FindIntEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int64_t p2, std::int64_t p3, std::int32_t p4, std::int32_t p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FindIntEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(243, FindIntEx, w_FindIntEx, "高级搜索内存整数", "FindIntEx", "按步长和内存保护过滤条件只读搜索进程内匹配的整数地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索整数下界"), edk::arg("最大值", "搜索整数上界"), edk::arg("类型", "模式或数据类型编号"), edk::arg("步长", "内存扫描地址对齐步长"), edk::arg("多线程", "是否多线程扫描"), edk::arg("模式", "操作模式编号"))

static std::string w_FindFloatEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, float p2, float p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().FindFloatEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(244, FindFloatEx, w_FindFloatEx, "高级搜索内存单精度", "FindFloatEx", "按步长和保护过滤条件只读搜索进程内匹配的单精度浮点地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索单精度下界"), edk::arg("最大值", "搜索单精度上界"), edk::arg("步长", "内存扫描地址对齐步长"), edk::arg("多线程", "是否多线程扫描"), edk::arg("模式", "操作模式编号"))

static std::string w_FindDoubleEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, double p2, double p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().FindDoubleEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(245, FindDoubleEx, w_FindDoubleEx, "高级搜索内存双精度", "FindDoubleEx", "按步长和保护过滤条件只读搜索进程内匹配的双精度浮点地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索双精度下界"), edk::arg("最大值", "搜索双精度上界"), edk::arg("步长", "内存扫描地址对齐步长"), edk::arg("多线程", "是否多线程扫描"), edk::arg("模式", "操作模式编号"))

static std::string w_FindStringEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::int32_t p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().FindStringEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(246, FindStringEx, w_FindStringEx, "高级搜索内存文本", "FindStringEx", "按步长和保护过滤条件只读搜索进程内匹配的字符串地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("文本值", "待转换或搜索的字符串"), edk::arg("类型", "模式或数据类型编号"), edk::arg("步长", "内存扫描地址对齐步长"), edk::arg("多线程", "是否多线程扫描"), edk::arg("模式", "操作模式编号"))

static std::string w_FindDataEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::int32_t p3, std::int32_t p4, std::int32_t p5) {
    return me->get().FindDataEx(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(247, FindDataEx, w_FindDataEx, "高级搜索内存特征码", "FindDataEx", "按步长和保护过滤条件只读搜索进程内匹配的特征码地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("数据", "数据内容、缓冲地址或特征码"), edk::arg("步长", "内存扫描地址对齐步长"), edk::arg("多线程", "是否多线程扫描"), edk::arg("模式", "操作模式编号"))

static std::int32_t w_EnableRealMouse(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().EnableRealMouse(p0, p1, p2);
}
MV_DUAL_METHOD(248, EnableRealMouse, w_EnableRealMouse, "开启拟真鼠标轨迹", "EnableRealMouse", "启用 4 种拟真鼠标移动轨迹（直线抖动、随机逼近、二次/三次贝塞尔曲线）。", edk::arg("启用标志", "0 关闭，1 开启"), edk::arg("步进延时", "拟真鼠标每步基准延时（毫秒）"), edk::arg("步进距离", "拟真鼠标每步基准距离（像素）"))

static std::int32_t w_EnableRealKeypad(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableRealKeypad(p0);
}
MV_DUAL_METHOD(249, EnableRealKeypad, w_EnableRealKeypad, "开启拟真键盘节奏", "EnableRealKeypad", "启用键盘点击时长的随机波动模拟。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_SendStringIme(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SendStringIme(p0);
}
MV_DUAL_METHOD(250, SendStringIme, w_SendStringIme, "Unicode输入文本", "SendStringIme", "通过 SendInput Unicode 事件向当前焦点窗口输入任意中英文字符。", edk::arg("文本", "字符串内容"))

static std::int32_t w_FoobarDrawLine(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::string_view p5, std::int32_t p6, std::int32_t p7) {
    return me->get().FoobarDrawLine(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(251, FoobarDrawLine, w_FoobarDrawLine, "叠加层绘制直线", "FoobarDrawLine", "在叠加层画布两点之间绘制指定颜色、线型和宽度的直线。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("线型", "0 虚线，1 实线"), edk::arg("宽度", "宽度（像素）"))

static std::string w_FindStrEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(252, FindStrEx, w_FindStrEx, "查找文字全部", "FindStrEx", "查找区域内全部匹配目标字符串的位置，返回 序号,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_IsBind(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().IsBind(p0);
}
MV_DUAL_METHOD(253, IsBind, w_IsBind, "判断窗口是否绑定", "IsBind", "检查指定窗口句柄当前是否已被本对象绑定（已绑定返回 1）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_SetDisplayDelay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetDisplayDelay(p0);
}
MV_DUAL_METHOD(254, SetDisplayDelay, w_SetDisplayDelay, "设置截图延时", "SetDisplayDelay", "设置每次实时截屏前的可选延迟毫秒数。", edk::arg("时长", "时间参数"))

static std::int32_t w_GetDmCount(edk::self<MvHandle> me) {
    return me->get().GetDmCount();
}
MV_DUAL_METHOD(255, GetDmCount, w_GetDmCount, "取存活对象总数", "GetDmCount", "返回当前进程中存活的机器识图核心对象总数。")

static std::int32_t w_DisableScreenSave(edk::self<MvHandle> me) {
    return me->get().DisableScreenSave();
}
MV_DUAL_METHOD(256, DisableScreenSave, w_DisableScreenSave, "禁用屏幕保护", "DisableScreenSave", "关闭系统屏幕保护程序激活状态。")

static std::int32_t w_DisablePowerSave(edk::self<MvHandle> me) {
    return me->get().DisablePowerSave();
}
MV_DUAL_METHOD(257, DisablePowerSave, w_DisablePowerSave, "禁用系统节能休眠", "DisablePowerSave", "阻止系统在空闲时自动进入睡眠状态。")

static std::int32_t w_SetMemoryHwndAsProcessId(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetMemoryHwndAsProcessId(p0);
}
MV_DUAL_METHOD(258, SetMemoryHwndAsProcessId, w_SetMemoryHwndAsProcessId, "设置内存参数为PID", "SetMemoryHwndAsProcessId", "控制内存读/搜接口的首参直接按进程 PID 还是窗口句柄解析。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_FindShape(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindShape(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(259, FindShape, w_FindShape, "查找形状特征", "FindShape", "根据与锚点颜色相同/不同的相对像素点集查找几何形状位置。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindShapeE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().FindShapeE(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(260, FindShapeE, w_FindShapeE, "查找形状简版", "FindShapeE", "查找形状并返回 x|y（未找到返回 -1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindShapeEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().FindShapeEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(261, FindShapeEx, w_FindShapeEx, "查找形状全部", "FindShapeEx", "查找区域内全部符合形状特征的坐标，返回 x列表|y列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindStrS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindStrS(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(262, FindStrS, w_FindStrS, "查找文字返回文本", "FindStrS", "查找首个匹配字符串并返回匹配到的文本内容及坐标。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindStrExS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrExS(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(263, FindStrExS, w_FindStrExS, "查找文字全部带文本", "FindStrExS", "查找全部匹配字符串并返回 文本,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_FindStrFastS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindStrFastS(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(264, FindStrFastS, w_FindStrFastS, "快速找字返回文本", "FindStrFastS", "快速查找首个匹配字符串并返回匹配文本及坐标。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindStrFastExS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrFastExS(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(265, FindStrFastExS, w_FindStrFastExS, "快速找字全部带文本", "FindStrFastExS", "快速查找全部匹配字符串并返回 文本,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_FindPicS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindPicS(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(266, FindPicS, w_FindPicS, "区域找图返回文件名", "FindPicS", "查找首个匹配图片并返回命中图片的文件名及坐标。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindPicExS(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindPicExS(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(267, FindPicExS, w_FindPicExS, "区域找图全部带文件名", "FindPicExS", "查找全部匹配图片并返回 文件名,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_ClearDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().ClearDict(p0);
}
MV_DUAL_METHOD(268, ClearDict, w_ClearDict, "清空字库槽位", "ClearDict", "清空指定编号槽位中的所有字模数据与索引。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_GetMachineCodeNoMac(edk::self<MvHandle> me) {
    return me->get().GetMachineCodeNoMac();
}
MV_DUAL_METHOD(269, GetMachineCodeNoMac, w_GetMachineCodeNoMac, "取无网卡本机特征码", "GetMachineCodeNoMac", "仅基于本机磁盘卷序列号生成本地标识摘要。")

static std::int32_t w_GetClientRect(edk::self<MvHandle> me, std::int32_t p0, edk::byref<std::int32_t> p1, edk::byref<std::int32_t> p2, edk::byref<std::int32_t> p3, edk::byref<std::int32_t> p4) {
    std::int32_t v1 = p1.get();
    std::int32_t v2 = p2.get();
    std::int32_t v3 = p3.get();
    std::int32_t v4 = p4.get();
    auto r = me->get().GetClientRect(p0, v1, v2, v3, v4);
    p1.set(v1);
    p2.set(v2);
    p3.set(v3);
    p4.set(v4);
    return r;
}
MV_DUAL_METHOD(270, GetClientRect, w_GetClientRect, "取窗口客户区屏幕矩形", "GetClientRect", "获取指定窗口客户区在屏幕坐标系下的边界矩形。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("左上X", "输出参数：区域左上角横坐标"), edk::arg("左上Y", "输出参数：区域左上角纵坐标"), edk::arg("右下X", "输出参数：区域右下角横坐标（不含）"), edk::arg("右下Y", "输出参数：区域右下角纵坐标（不含）"))

static std::int32_t w_EnableFakeActive(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableFakeActive(p0);
}
MV_DUAL_METHOD(271, EnableFakeActive, w_EnableFakeActive, "兼容伪激活状态", "EnableFakeActive", "兼容接口：旧版注入式窗口伪激活（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_GetScreenDataBmp(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, edk::byref<std::int32_t> p4, edk::byref<std::int32_t> p5) {
    std::int32_t v4 = p4.get();
    std::int32_t v5 = p5.get();
    auto r = me->get().GetScreenDataBmp(p0, p1, p2, p3, v4, v5);
    p4.set(v4);
    p5.set(v5);
    return r;
}
MV_DUAL_METHOD(272, GetScreenDataBmp, w_GetScreenDataBmp, "获取区域BMP内存数据", "GetScreenDataBmp", "截取指定区域并编码为完整 24 位 BMP 内存缓冲，输出句柄与字节长度。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("数据", "输出参数：数据内容、缓冲地址或特征码"), edk::arg("大小", "输出参数：数据字节长度"))

static std::int32_t w_EncodeFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().EncodeFile(p0, p1);
}
MV_DUAL_METHOD(273, EncodeFile, w_EncodeFile, "加密资源文件", "EncodeFile", "使用指定密码将本地文件原地加密为兼容资源格式。", edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::string w_GetCursorShapeEx(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetCursorShapeEx(p0);
}
MV_DUAL_METHOD(274, GetCursorShapeEx, w_GetCursorShapeEx, "高级取鼠标形状特征", "GetCursorShapeEx", "按类型（0 掩码 / 1 彩色位图）计算当前鼠标光标的特征哈希值。", edk::arg("类型", "模式或数据类型编号"))

static std::int32_t w_FaqCancel(edk::self<MvHandle> me) {
    return me->get().FaqCancel();
}
MV_DUAL_METHOD(275, FaqCancel, w_FaqCancel, "兼容取消答题请求", "FaqCancel", "兼容接口：取消旧版答题等待（本版返回 0）。")

static std::string w_IntToData(edk::self<MvHandle> me, std::int64_t p0, std::int32_t p1) {
    return me->get().IntToData(p0, p1);
}
MV_DUAL_METHOD(276, IntToData, w_IntToData, "整数转十六进制字节", "IntToData", "将整数按小端序及指定位宽（0=32位,1=16位,2=8位,3=64位）转为字节串。", edk::arg("整数值", "待转换整数"), edk::arg("类型", "模式或数据类型编号"))

static std::string w_FloatToData(edk::self<MvHandle> me, float p0) {
    return me->get().FloatToData(p0);
}
MV_DUAL_METHOD(277, FloatToData, w_FloatToData, "单精度转十六进制字节", "FloatToData", "将 32 位单精度浮点数按小端序转为 4 字节十六进制串。", edk::arg("浮点值", "待转换单精度浮点数"))

static std::string w_DoubleToData(edk::self<MvHandle> me, double p0) {
    return me->get().DoubleToData(p0);
}
MV_DUAL_METHOD(278, DoubleToData, w_DoubleToData, "双精度转十六进制字节", "DoubleToData", "将 64 位双精度浮点数按小端序转为 8 字节十六进制串。", edk::arg("双精度值", "待转换双精度浮点数"))

static std::string w_StringToData(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().StringToData(p0, p1);
}
MV_DUAL_METHOD(279, StringToData, w_StringToData, "文本转十六进制字节", "StringToData", "将文本按指定编码（0=GBK,1=UTF-16LE,2=UTF-8）转为十六进制字节串。", edk::arg("文本值", "待转换或搜索的字符串"), edk::arg("类型", "模式或数据类型编号"))

static std::int32_t w_SetMemoryFindResultToFile(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetMemoryFindResultToFile(p0);
}
MV_DUAL_METHOD(280, SetMemoryFindResultToFile, w_SetMemoryFindResultToFile, "设置内存搜索结果文件", "SetMemoryFindResultToFile", "指定将内存搜索结果同步输出保存的本地文件路径。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_EnableBind(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableBind(p0);
}
MV_DUAL_METHOD(281, EnableBind, w_EnableBind, "启停窗口绑定能力", "EnableBind", "开启或暂停当前对象的窗口绑定操作（0 禁用，1 启用）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_SetSimMode(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetSimMode(p0);
}
MV_DUAL_METHOD(282, SetSimMode, w_SetSimMode, "兼容设置模拟驱动模式", "SetSimMode", "兼容接口：仅保留标准 Win32 用户态输入模式（本版返回 0）。", edk::arg("模式", "操作模式编号"))

static std::int32_t w_LockMouseRect(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().LockMouseRect(p0, p1, p2, p3);
}
MV_DUAL_METHOD(283, LockMouseRect, w_LockMouseRect, "限制鼠标活动区域", "LockMouseRect", "将系统鼠标活动范围限定在指定矩形内（全 0 解除限制）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"))

static std::int32_t w_SendPaste(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SendPaste(p0);
}
MV_DUAL_METHOD(284, SendPaste, w_SendPaste, "发送粘贴消息", "SendPaste", "向目标窗口发送 WM_PASTE 剪贴板粘贴消息。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_IsDisplayDead(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4) {
    return me->get().IsDisplayDead(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(285, IsDisplayDead, w_IsDisplayDead, "检测画面是否卡死", "IsDisplayDead", "间隔指定秒数两次截屏并逐像素比对，判断区域画面是否静止无变化。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("时长", "时间参数"))

static std::int32_t w_GetKeyState(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetKeyState(p0);
}
MV_DUAL_METHOD(286, GetKeyState, w_GetKeyState, "取按键实时状态", "GetKeyState", "查询指定虚拟键码当前是否处于物理按下状态（按下返回 1）。", edk::arg("虚拟键码", "Windows 虚拟键码 VK_*"))

static std::int32_t w_CopyFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::int32_t p2) {
    return me->get().CopyFile(p0, p1, p2);
}
MV_DUAL_METHOD(287, CopyFile, w_CopyFile, "复制文件", "CopyFile", "将源文件复制到目标路径，可控制是否覆盖已有文件。", edk::arg("源文件", "源文件路径"), edk::arg("目标文件", "目标文件路径"), edk::arg("覆盖标志", "0 不覆盖，1 覆盖已存在文件"))

static std::int32_t w_IsFileExist(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().IsFileExist(p0);
}
MV_DUAL_METHOD(288, IsFileExist, w_IsFileExist, "判断文件是否存在", "IsFileExist", "检查指定路径文件是否存在且不是目录（存在返回 1）。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_DeleteFile(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().DeleteFile(p0);
}
MV_DUAL_METHOD(289, DeleteFile, w_DeleteFile, "删除文件", "DeleteFile", "删除指定路径的本地文件。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_MoveFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().MoveFile(p0, p1);
}
MV_DUAL_METHOD(290, MoveFile, w_MoveFile, "移动或重命名文件", "MoveFile", "将文件移动或重命名到目标路径。", edk::arg("源文件", "源文件路径"), edk::arg("目标文件", "目标文件路径"))

static std::int32_t w_CreateFolder(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().CreateFolder(p0);
}
MV_DUAL_METHOD(291, CreateFolder, w_CreateFolder, "创建目录", "CreateFolder", "递归创建指定路径的文件夹目录。", edk::arg("目录路径", "文件夹路径"))

static std::int32_t w_DeleteFolder(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().DeleteFolder(p0);
}
MV_DUAL_METHOD(292, DeleteFolder, w_DeleteFolder, "删除目录", "DeleteFolder", "递归删除指定文件夹及其下全部文件。", edk::arg("目录路径", "文件夹路径"))

static std::int32_t w_GetFileLength(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetFileLength(p0);
}
MV_DUAL_METHOD(293, GetFileLength, w_GetFileLength, "取文件字节长度", "GetFileLength", "获取指定本地文件的字节大小。", edk::arg("文件路径", "本地文件路径"))

static std::string w_ReadFile(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().ReadFile(p0);
}
MV_DUAL_METHOD(294, ReadFile, w_ReadFile, "读取文件全部文本", "ReadFile", "读取指定文件的完整内容并以字符串返回。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_WaitKey(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().WaitKey(p0, p1);
}
MV_DUAL_METHOD(295, WaitKey, w_WaitKey, "等待按键触发", "WaitKey", "阻塞等待指定键码（或 0 表示任意键）按下，支持超时毫秒设置。", edk::arg("虚拟键码", "等待的虚拟键码（0 表示任意键）"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::int32_t w_DeleteIni(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().DeleteIni(p0, p1, p2);
}
MV_DUAL_METHOD(296, DeleteIni, w_DeleteIni, "删除INI键或节", "DeleteIni", "删除 INI 文件中的指定键（键名为空时删除整个节）。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_DeleteIniPwd(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2, std::string_view p3) {
    return me->get().DeleteIniPwd(p0, p1, p2, p3);
}
MV_DUAL_METHOD(297, DeleteIniPwd, w_DeleteIniPwd, "删除加密INI键或节", "DeleteIniPwd", "使用密码解密并删除加密 INI 中的指定键或节后重新加密。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("文件路径", "本地文件路径"), edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_EnableSpeedDx(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableSpeedDx(p0);
}
MV_DUAL_METHOD(298, EnableSpeedDx, w_EnableSpeedDx, "兼容DX加速开关", "EnableSpeedDx", "兼容接口：旧版注入式渲染加速开关（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_EnableIme(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableIme(p0);
}
MV_DUAL_METHOD(299, EnableIme, w_EnableIme, "开关窗口输入法", "EnableIme", "打开或关闭绑定/前台窗口的 IME 输入法开关状态。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_Reg(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().Reg(p0, p1);
}
MV_DUAL_METHOD(300, Reg, w_Reg, "兼容基础注册", "Reg", "自用免授权版：直接返回 1 表示就绪。", edk::arg("注册码", "兼容占位参数"), edk::arg("版本", "版本标识文本"))

static std::string w_SelectFile(edk::self<MvHandle> me) {
    return me->get().SelectFile();
}
MV_DUAL_METHOD(301, SelectFile, w_SelectFile, "弹出文件选择框", "SelectFile", "打开系统标准文件选择对话框并返回所选文件路径。")

static std::string w_SelectDirectory(edk::self<MvHandle> me) {
    return me->get().SelectDirectory();
}
MV_DUAL_METHOD(302, SelectDirectory, w_SelectDirectory, "弹出目录选择框", "SelectDirectory", "打开系统标准文件夹浏览对话框并返回所选目录路径。")

static std::int32_t w_LockDisplay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().LockDisplay(p0);
}
MV_DUAL_METHOD(303, LockDisplay, w_LockDisplay, "锁定当前画面帧", "LockDisplay", "锁定当前截屏帧供后续多次图色/OCR 复用（0 解除锁定，1 锁定）。", edk::arg("锁定标志", "0 解锁，1 锁定"))

static std::int32_t w_FoobarSetSave(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::string_view p3) {
    return me->get().FoobarSetSave(p0, p1, p2, p3);
}
MV_DUAL_METHOD(304, FoobarSetSave, w_FoobarSetSave, "叠加层设置日志落盘", "FoobarSetSave", "配置叠加层打印日志时自动附带前缀并追加保存到本地文件。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文件路径", "本地文件路径"), edk::arg("启用标志", "0 关闭，1 开启"), edk::arg("日志前缀", "每行输出附带的前缀文本"))

static std::string w_EnumWindowSuper(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::string_view p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().EnumWindowSuper(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(305, EnumWindowSuper, w_EnumWindowSuper, "复合条件枚举窗口", "EnumWindowSuper", "按两组自由条件枚举匹配顶层窗口句柄并支持排序。", edk::arg("条件1内容", "第一组匹配内容"), edk::arg("条件1类型", "第一组匹配字段编号"), edk::arg("条件1方式", "0 模糊匹配，1 精确匹配"), edk::arg("条件2内容", "第二组匹配内容"), edk::arg("条件2类型", "第二组匹配字段编号"), edk::arg("条件2方式", "0 模糊匹配，1 精确匹配"), edk::arg("是否排序", "1 按句柄排序，0 不排序"))

static std::int32_t w_DownloadFile(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::int32_t p2) {
    return me->get().DownloadFile(p0, p1, p2);
}
MV_DUAL_METHOD(306, DownloadFile, w_DownloadFile, "下载网络文件", "DownloadFile", "使用 WinHTTP 下载指定 HTTP/HTTPS URL 内容到本地文件。", edk::arg("网址", "HTTP/HTTPS 下载链接"), edk::arg("保存路径", "本地保存文件路径"), edk::arg("超时秒数", "网络请求超时秒数"))

static std::int32_t w_EnableKeypadMsg(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableKeypadMsg(p0);
}
MV_DUAL_METHOD(307, EnableKeypadMsg, w_EnableKeypadMsg, "兼容键盘消息过滤", "EnableKeypadMsg", "兼容接口：旧版后台键盘消息过滤开关（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_EnableMouseMsg(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableMouseMsg(p0);
}
MV_DUAL_METHOD(308, EnableMouseMsg, w_EnableMouseMsg, "兼容鼠标消息过滤", "EnableMouseMsg", "兼容接口：旧版后台鼠标消息过滤开关（本版返回 0）。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_RegNoMac(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().RegNoMac(p0, p1);
}
MV_DUAL_METHOD(309, RegNoMac, w_RegNoMac, "兼容无网卡注册", "RegNoMac", "自用免授权版：直接返回 1 表示就绪。", edk::arg("注册码", "兼容占位参数"), edk::arg("版本", "版本标识文本"))

static std::int32_t w_RegExNoMac(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().RegExNoMac(p0, p1, p2);
}
MV_DUAL_METHOD(310, RegExNoMac, w_RegExNoMac, "兼容无网卡扩展注册", "RegExNoMac", "自用免授权版：直接返回 1 表示就绪。", edk::arg("注册码", "兼容占位参数"), edk::arg("版本", "版本标识文本"), edk::arg("服务器地址", "兼容占位参数"))

static std::int32_t w_SetEnumWindowDelay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetEnumWindowDelay(p0);
}
MV_DUAL_METHOD(311, SetEnumWindowDelay, w_SetEnumWindowDelay, "设置枚举窗口延时", "SetEnumWindowDelay", "设置枚举窗口前附加的可选延时毫秒数。", edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_FindMulColor(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().FindMulColor(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(312, FindMulColor, w_FindMulColor, "检测多色同时存在", "FindMulColor", "判断区域内是否同时存在全部由 | 分隔的指定颜色（全部存在返回 1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_GetDict(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetDict(p0, p1);
}
MV_DUAL_METHOD(313, GetDict, w_GetDict, "取字库指定条目", "GetDict", "按槽位编号和条目序号读取字库中的原始定义文本。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("条目序号", "字库内条目索引（从 0 开始）"))

static std::int32_t w_GetBindWindow(edk::self<MvHandle> me) {
    return me->get().GetBindWindow();
}
MV_DUAL_METHOD(314, GetBindWindow, w_GetBindWindow, "取当前绑定窗口", "GetBindWindow", "返回当前对象已绑定的窗口句柄（未绑定返回 0）。")

static std::int32_t w_FoobarStartGif(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3, std::int32_t p4, std::int32_t p5) {
    return me->get().FoobarStartGif(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(315, FoobarStartGif, w_FoobarStartGif, "叠加层绘制动图首帧", "FoobarStartGif", "在叠加层指定坐标绘制图像并关联动画标识。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("循环次数", "动画重复次数"), edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_FoobarStopGif(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3) {
    return me->get().FoobarStopGif(p0, p1, p2, p3);
}
MV_DUAL_METHOD(316, FoobarStopGif, w_FoobarStopGif, "叠加层停止动图", "FoobarStopGif", "停止叠加层指定坐标关联的图像显示。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"))

static std::int32_t w_FreeProcessMemory(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FreeProcessMemory(p0);
}
MV_DUAL_METHOD(317, FreeProcessMemory, w_FreeProcessMemory, "整理进程工作集内存", "FreeProcessMemory", "调用 EmptyWorkingSet 释放指定进程多余的物理内存工作集。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::string w_ReadFileData(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2) {
    return me->get().ReadFileData(p0, p1, p2);
}
MV_DUAL_METHOD(318, ReadFileData, w_ReadFileData, "读取文件指定字节段", "ReadFileData", "读取文件 [起始, 结束) 区间字节并返回大写十六进制串。", edk::arg("文件路径", "本地文件路径"), edk::arg("起始位置", "文件起始字节偏移"), edk::arg("结束位置", "文件结束字节偏移（不含）"))

static std::int64_t w_VirtualAllocEx(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().VirtualAllocEx(p0, p1, p2, p3);
}
MV_DUAL_METHOD(319, VirtualAllocEx, w_VirtualAllocEx, "兼容远程分配内存", "VirtualAllocEx", "安全边界限制：不支持向外部进程分配内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("大小", "数据字节长度"), edk::arg("类型", "模式或数据类型编号"))

static std::int32_t w_VirtualFreeEx(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1) {
    return me->get().VirtualFreeEx(p0, p1);
}
MV_DUAL_METHOD(320, VirtualFreeEx, w_VirtualFreeEx, "兼容远程释放内存", "VirtualFreeEx", "安全边界限制：不支持释放外部进程内存（本版返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"))

static std::string w_GetCommandLine(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetCommandLine(p0);
}
MV_DUAL_METHOD(321, GetCommandLine, w_GetCommandLine, "取进程启动命令行", "GetCommandLine", "获取当前进程启动时的完整命令行字符串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_TerminateProcess(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().TerminateProcess(p0);
}
MV_DUAL_METHOD(322, TerminateProcess, w_TerminateProcess, "结束指定进程", "TerminateProcess", "强制结束指定 PID 对应的用户态进程。", edk::arg("进程ID", "目标进程 PID"))

static std::string w_GetNetTimeByIp(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetNetTimeByIp(p0);
}
MV_DUAL_METHOD(323, GetNetTimeByIp, w_GetNetTimeByIp, "按地址取时间文本", "GetNetTimeByIp", "返回标准格式时间字符串。", edk::arg("服务器地址", "兼容占位参数"))

static std::string w_EnumProcess(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().EnumProcess(p0);
}
MV_DUAL_METHOD(324, EnumProcess, w_EnumProcess, "按名称枚举进程PID", "EnumProcess", "按进程名（空则全部）枚举匹配进程的 PID 逗号分隔列表。", edk::arg("名称", "名称标识"))

static std::string w_GetProcessInfo(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetProcessInfo(p0);
}
MV_DUAL_METHOD(325, GetProcessInfo, w_GetProcessInfo, "取进程详细信息", "GetProcessInfo", "返回指定 PID 进程的名称、完整路径及内存占用信息。", edk::arg("进程ID", "目标进程 PID"))

static std::int64_t w_ReadIntAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2) {
    return me->get().ReadIntAddr(p0, p1, p2);
}
MV_DUAL_METHOD(326, ReadIntAddr, w_ReadIntAddr, "按数值地址只读整数", "ReadIntAddr", "直接按 64 位数值地址只读目标进程整数值。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"))

static std::string w_ReadDataAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1, std::int32_t p2) {
    return me->get().ReadDataAddr(p0, p1, p2);
}
MV_DUAL_METHOD(327, ReadDataAddr, w_ReadDataAddr, "按数值地址只读字节串", "ReadDataAddr", "直接按 64 位数值地址只读目标进程字节并返回十六进制串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("长度", "读取或写入字节长度"))

static double w_ReadDoubleAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1) {
    return me->get().ReadDoubleAddr(p0, p1);
}
MV_DUAL_METHOD(328, ReadDoubleAddr, w_ReadDoubleAddr, "按数值地址只读双精度", "ReadDoubleAddr", "直接按 64 位数值地址只读目标进程 64 位浮点数。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"))

static float w_ReadFloatAddr(edk::self<MvHandle> me, std::int32_t p0, std::int64_t p1) {
    return me->get().ReadFloatAddr(p0, p1);
}
MV_DUAL_METHOD(329, ReadFloatAddr, w_ReadFloatAddr, "按数值地址只读单精度", "ReadFloatAddr", "直接按 64 位数值地址只读目标进程 32 位浮点数。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"))

