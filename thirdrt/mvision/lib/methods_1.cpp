// EDK v2 方法绑定（110..219）
#include "common.hpp"

using mv_lib::MvHandle;

static std::int64_t w_ReadInt(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2) {
    return me->get().ReadInt(p0, p1, p2);
}
MV_DUAL_METHOD(110, ReadInt, w_ReadInt, "只读内存整数", "ReadInt", "按表达式地址只读目标进程中的整数值（支持多级偏移与模块名）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"))

static float w_ReadFloat(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().ReadFloat(p0, p1);
}
MV_DUAL_METHOD(111, ReadFloat, w_ReadFloat, "只读内存单精度浮点", "ReadFloat", "按表达式地址只读目标进程中的 32 位浮点数。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"))

static double w_ReadDouble(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().ReadDouble(p0, p1);
}
MV_DUAL_METHOD(112, ReadDouble, w_ReadDouble, "只读内存双精度浮点", "ReadDouble", "按表达式地址只读目标进程中的 64 位浮点数。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"))

static std::string w_FindInt(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int64_t p2, std::int64_t p3, std::int32_t p4) {
    return me->get().FindInt(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(113, FindInt, w_FindInt, "搜索内存整数", "FindInt", "只读扫描目标进程地址区间内匹配范围的整数地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索整数下界"), edk::arg("最大值", "搜索整数上界"), edk::arg("类型", "模式或数据类型编号"))

static std::string w_FindFloat(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, float p2, float p3) {
    return me->get().FindFloat(p0, p1, p2, p3);
}
MV_DUAL_METHOD(114, FindFloat, w_FindFloat, "搜索内存单精度浮点", "FindFloat", "只读扫描目标进程地址区间内匹配范围的单精度浮点地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索单精度下界"), edk::arg("最大值", "搜索单精度上界"))

static std::string w_FindDouble(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, double p2, double p3) {
    return me->get().FindDouble(p0, p1, p2, p3);
}
MV_DUAL_METHOD(115, FindDouble, w_FindDouble, "搜索内存双精度浮点", "FindDouble", "只读扫描目标进程地址区间内匹配范围的双精度浮点地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("最小值", "搜索双精度下界"), edk::arg("最大值", "搜索双精度上界"))

static std::string w_FindString(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::int32_t p3) {
    return me->get().FindString(p0, p1, p2, p3);
}
MV_DUAL_METHOD(116, FindString, w_FindString, "搜索内存文本", "FindString", "只读扫描目标进程地址区间内匹配指定字符串的地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("文本值", "待转换或搜索的字符串"), edk::arg("类型", "模式或数据类型编号"))

static std::int64_t w_GetModuleBaseAddr(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().GetModuleBaseAddr(p0, p1);
}
MV_DUAL_METHOD(117, GetModuleBaseAddr, w_GetModuleBaseAddr, "取进程模块基址", "GetModuleBaseAddr", "获取指定窗口或进程内目标模块（EXE/DLL）的加载基地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("模块名", "进程内模块文件名（如 kernel32.dll）"))

static std::string w_MoveToEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().MoveToEx(p0, p1, p2, p3);
}
MV_DUAL_METHOD(118, MoveToEx, w_MoveToEx, "随机范围移动鼠标", "MoveToEx", "在指定矩形范围内随机选取一点并移动鼠标至该位置，返回实际坐标。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::string w_MatchPicName(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().MatchPicName(p0);
}
MV_DUAL_METHOD(119, MatchPicName, w_MatchPicName, "通配符匹配图片名", "MatchPicName", "按 * 和 ? 通配符在工作目录中展开匹配的图片文件名列表。", edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"))

static std::int32_t w_AddDict(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().AddDict(p0, p1);
}
MV_DUAL_METHOD(120, AddDict, w_AddDict, "动态追加字库条目", "AddDict", "向指定字库槽位动态添加一条点阵字库定义并更新索引。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("字库条目", "单条点阵字库定义文本"))

static std::int32_t w_EnterCri(edk::self<MvHandle> me) {
    return me->get().EnterCri();
}
MV_DUAL_METHOD(121, EnterCri, w_EnterCri, "进入临界区", "EnterCri", "加锁全局递归临界区，用于多线程同步。")

static std::int32_t w_LeaveCri(edk::self<MvHandle> me) {
    return me->get().LeaveCri();
}
MV_DUAL_METHOD(122, LeaveCri, w_LeaveCri, "离开临界区", "LeaveCri", "释放全局递归临界区锁。")

static std::int32_t w_WriteInt(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::int64_t p3) {
    return me->get().WriteInt(p0, p1, p2, p3);
}
MV_DUAL_METHOD(123, WriteInt, w_WriteInt, "兼容写内存整数", "WriteInt", "安全边界限制：不修改外部进程内存（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteFloat(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, float p2) {
    return me->get().WriteFloat(p0, p1, p2);
}
MV_DUAL_METHOD(124, WriteFloat, w_WriteFloat, "兼容写内存单精度", "WriteFloat", "安全边界限制：不修改外部进程内存（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteDouble(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, double p2) {
    return me->get().WriteDouble(p0, p1, p2);
}
MV_DUAL_METHOD(125, WriteDouble, w_WriteDouble, "兼容写内存双精度", "WriteDouble", "安全边界限制：不修改外部进程内存（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_WriteString(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::string_view p3) {
    return me->get().WriteString(p0, p1, p2, p3);
}
MV_DUAL_METHOD(126, WriteString, w_WriteString, "兼容写内存文本", "WriteString", "安全边界限制：不修改外部进程内存（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("值", "数值或文本内容"))

static std::int32_t w_AsmAdd(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().AsmAdd(p0);
}
MV_DUAL_METHOD(127, AsmAdd, w_AsmAdd, "兼容添加汇编指令", "AsmAdd", "安全边界限制：不支持远程汇编注入（本版安全空操作返回 0）。", edk::arg("汇编指令", "兼容占位参数"))

static std::int32_t w_AsmClear(edk::self<MvHandle> me) {
    return me->get().AsmClear();
}
MV_DUAL_METHOD(128, AsmClear, w_AsmClear, "兼容清空汇编缓冲", "AsmClear", "安全边界限制：不支持远程汇编注入（本版安全空操作返回 0）。")

static std::int64_t w_AsmCall(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().AsmCall(p0, p1);
}
MV_DUAL_METHOD(129, AsmCall, w_AsmCall, "兼容远程调用汇编", "AsmCall", "安全边界限制：不支持远程代码注入执行（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("模式", "操作模式编号"))

static std::int32_t w_FindMultiColor(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindMultiColor(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(130, FindMultiColor, w_FindMultiColor, "多点找色", "FindMultiColor", "按首点颜色及相对偏移颜色组合查找目标点（支持减号反色与 SSE2 加速）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("首点颜色", "首个锚点颜色描述"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindMultiColorEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindMultiColorEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(131, FindMultiColorEx, w_FindMultiColorEx, "多点找色全部", "FindMultiColorEx", "查找区域内全部满足多点颜色特征的坐标，返回 x列表|y列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("首点颜色", "首个锚点颜色描述"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_Assemble(edk::self<MvHandle> me, std::int64_t p0, std::int32_t p1) {
    return me->get().Assemble(p0, p1);
}
MV_DUAL_METHOD(132, Assemble, w_Assemble, "兼容汇编编码", "Assemble", "安全边界限制：不支持远程壳码汇编生成（本版返回空文本）。", edk::arg("基地址", "模块或代码基地址"), edk::arg("是否64位", "0 为 32 位，1 为 64 位"))

static std::string w_DisAssemble(edk::self<MvHandle> me, std::string_view p0, std::int64_t p1, std::int32_t p2) {
    return me->get().DisAssemble(p0, p1, p2);
}
MV_DUAL_METHOD(133, DisAssemble, w_DisAssemble, "兼容反汇编解码", "DisAssemble", "安全边界限制：不支持远程反汇编解码（本版返回空文本）。", edk::arg("机器码", "兼容占位参数"), edk::arg("基地址", "模块或代码基地址"), edk::arg("是否64位", "0 为 32 位，1 为 64 位"))

static std::int32_t w_SetWindowTransparent(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().SetWindowTransparent(p0, p1);
}
MV_DUAL_METHOD(134, SetWindowTransparent, w_SetWindowTransparent, "设置窗口透明度", "SetWindowTransparent", "设置指定窗口的 Alpha 不透明度（0~255）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("值", "数值或文本内容"))

static std::string w_ReadData(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2) {
    return me->get().ReadData(p0, p1, p2);
}
MV_DUAL_METHOD(135, ReadData, w_ReadData, "只读内存字节串", "ReadData", "按表达式地址只读目标进程指定字节数并返回大写十六进制串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_WriteData(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().WriteData(p0, p1, p2);
}
MV_DUAL_METHOD(136, WriteData, w_WriteData, "兼容写内存字节串", "WriteData", "安全边界限制：不修改外部进程内存（本版安全空操作返回 0）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("数据", "数据内容、缓冲地址或特征码"))

static std::string w_FindData(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().FindData(p0, p1, p2);
}
MV_DUAL_METHOD(137, FindData, w_FindData, "搜索内存特征码", "FindData", "只读扫描目标进程地址区间内匹配特征码（支持 ?? 通配符）的地址。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("地址范围", "搜索区间，格式：起始HEX-结束HEX"), edk::arg("数据", "数据内容、缓冲地址或特征码"))

static std::int32_t w_SetPicPwd(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetPicPwd(p0);
}
MV_DUAL_METHOD(138, SetPicPwd, w_SetPicPwd, "设置图片密码", "SetPicPwd", "设置加载加密 BMP 图片时使用的解密密码。", edk::arg("密码", "加解密密码字符串"))

static std::int32_t w_Log(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().Log(p0);
}
MV_DUAL_METHOD(139, Log, w_Log, "输出调试日志", "Log", "将日志消息输出至系统调试输出窗口（OutputDebugString）。", edk::arg("配置信息", "描述或日志文本"))

static std::string w_FindStrE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrE(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(140, FindStrE, w_FindStrE, "查找文字简版", "FindStrE", "查找字符串并返回 序号|x|y（未找到返回 -1|-1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_FindColorE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().FindColorE(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(141, FindColorE, w_FindColorE, "区域找色简版", "FindColorE", "区域找色并返回 x|y（未找到返回 -1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindPicE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindPicE(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(142, FindPicE, w_FindPicE, "区域找图简版", "FindPicE", "区域找图并返回 序号|x|y（未找到返回 -1|-1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_FindMultiColorE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindMultiColorE(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(143, FindMultiColorE, w_FindMultiColorE, "多点找色简版", "FindMultiColorE", "多点找色并返回 x|y（未找到返回 -1|-1）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("首点颜色", "首个锚点颜色描述"), edk::arg("偏移颜色", "相对偏移点颜色描述串"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_SetExactOcr(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetExactOcr(p0);
}
MV_DUAL_METHOD(144, SetExactOcr, w_SetExactOcr, "设置精准识字模式", "SetExactOcr", "开启或关闭点阵 OCR 的外围空白边界严格校验（0 关闭，1 开启）。", edk::arg("精准开关", "0 关闭，1 开启"))

static std::string w_ReadString(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::int32_t p3) {
    return me->get().ReadString(p0, p1, p2, p3);
}
MV_DUAL_METHOD(145, ReadString, w_ReadString, "只读内存文本", "ReadString", "按表达式地址只读目标进程中的 ANSI/UTF-16/UTF-8 字符串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("内存地址", "十六进制表达式或数值地址"), edk::arg("类型", "模式或数据类型编号"), edk::arg("长度", "读取或写入字节长度"))

static std::int32_t w_FoobarTextPrintDir(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().FoobarTextPrintDir(p0, p1);
}
MV_DUAL_METHOD(146, FoobarTextPrintDir, w_FoobarTextPrintDir, "叠加层设置打印方向", "FoobarTextPrintDir", "设置叠加层日志打印方向（0 从上到下，1 从下到上）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("查找方向", "扫描方向编号"))

static std::string w_OcrEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().OcrEx(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(147, OcrEx, w_OcrEx, "识别文字带坐标", "OcrEx", "识别区域文字并返回每个字符及坐标（格式：字$x$y|...）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_SetDisplayInput(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetDisplayInput(p0);
}
MV_DUAL_METHOD(148, SetDisplayInput, w_SetDisplayInput, "设置图色输入源", "SetDisplayInput", "切换图色与 OCR 数据源：screen、pic:文件路径 或 mem:地址,长度。", edk::arg("模式", "操作模式编号"))

static std::int32_t w_GetTime(edk::self<MvHandle> me) {
    return me->get().GetTime();
}
MV_DUAL_METHOD(149, GetTime, w_GetTime, "取系统开机毫秒", "GetTime", "返回系统启动后经过的毫秒时间戳。")

static std::int32_t w_GetScreenWidth(edk::self<MvHandle> me) {
    return me->get().GetScreenWidth();
}
MV_DUAL_METHOD(150, GetScreenWidth, w_GetScreenWidth, "取屏幕宽度", "GetScreenWidth", "返回主显示器的水平分辨率像素数。")

static std::int32_t w_GetScreenHeight(edk::self<MvHandle> me) {
    return me->get().GetScreenHeight();
}
MV_DUAL_METHOD(151, GetScreenHeight, w_GetScreenHeight, "取屏幕高度", "GetScreenHeight", "返回主显示器的垂直分辨率像素数。")

static std::int32_t w_BindWindowEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::string_view p3, std::string_view p4, std::int32_t p5) {
    return me->get().BindWindowEx(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(152, BindWindowEx, w_BindWindowEx, "高级绑定窗口", "BindWindowEx", "以安全非注入方式绑定窗口进行后台截图（GDI/PrintWindow）与窗口消息键鼠控制。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("显示模式", "截屏方式：normal / gdi / gdi2 / dx"), edk::arg("鼠标模式", "鼠标方式：normal / windows"), edk::arg("键盘模式", "键盘方式：normal / windows"), edk::arg("公共属性", "附加公共属性描述（可为空）"), edk::arg("模式", "操作模式编号"))

static std::string w_GetDiskSerial(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetDiskSerial(p0);
}
MV_DUAL_METHOD(153, GetDiskSerial, w_GetDiskSerial, "取磁盘卷序列号", "GetDiskSerial", "读取系统磁盘卷序列号十六进制文本。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_Md5(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().Md5(p0);
}
MV_DUAL_METHOD(154, Md5, w_Md5, "计算MD5摘要", "Md5", "计算输入字符串的 32 位小写 MD5 哈希值。", edk::arg("文本", "字符串内容"))

static std::string w_GetMac(edk::self<MvHandle> me) {
    return me->get().GetMac();
}
MV_DUAL_METHOD(155, GetMac, w_GetMac, "取网卡MAC地址", "GetMac", "获取本机首个有效网络适配器的 MAC 地址。")

static std::int32_t w_ActiveInputMethod(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().ActiveInputMethod(p0, p1);
}
MV_DUAL_METHOD(156, ActiveInputMethod, w_ActiveInputMethod, "激活指定输入法", "ActiveInputMethod", "切换指定窗口或当前进程的活动键盘布局/输入法。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("标识", "句柄或标识符"))

static std::int32_t w_CheckInputMethod(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().CheckInputMethod(p0, p1);
}
MV_DUAL_METHOD(157, CheckInputMethod, w_CheckInputMethod, "检测指定输入法", "CheckInputMethod", "判断指定窗口当前是否处于目标键盘布局/输入法状态。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("标识", "句柄或标识符"))

static std::int32_t w_FindInputMethod(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().FindInputMethod(p0);
}
MV_DUAL_METHOD(158, FindInputMethod, w_FindInputMethod, "查找系统输入法", "FindInputMethod", "检测系统中是否已安装匹配名称或句柄的输入法。", edk::arg("标识", "句柄或标识符"))

static std::int32_t w_GetCursorPos(edk::self<MvHandle> me, edk::byref<std::int32_t> p0, edk::byref<std::int32_t> p1) {
    std::int32_t v0 = p0.get();
    std::int32_t v1 = p1.get();
    auto r = me->get().GetCursorPos(v0, v1);
    p0.set(v0);
    p1.set(v1);
    return r;
}
MV_DUAL_METHOD(159, GetCursorPos, w_GetCursorPos, "取鼠标位置", "GetCursorPos", "获取当前鼠标指针坐标（后台消息模式下返回虚拟坐标）。", edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::int32_t w_BindWindow(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::string_view p3, std::int32_t p4) {
    return me->get().BindWindow(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(160, BindWindow, w_BindWindow, "绑定窗口", "BindWindow", "以安全非注入方式绑定目标窗口（normal/gdi/gdi2/dx 截图，normal/windows 键鼠）。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("显示模式", "截屏方式：normal / gdi / gdi2 / dx"), edk::arg("鼠标模式", "鼠标方式：normal / windows"), edk::arg("键盘模式", "键盘方式：normal / windows"), edk::arg("模式", "操作模式编号"))

static std::int32_t w_FindWindow(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().FindWindow(p0, p1);
}
MV_DUAL_METHOD(161, FindWindow, w_FindWindow, "查找顶层窗口", "FindWindow", "按窗口类名与标题模糊查找顶层窗口句柄。", edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"))

static std::int32_t w_GetScreenDepth(edk::self<MvHandle> me) {
    return me->get().GetScreenDepth();
}
MV_DUAL_METHOD(162, GetScreenDepth, w_GetScreenDepth, "取屏幕色深", "GetScreenDepth", "返回主显示器每像素位深（通常为 32 位）。")

static std::int32_t w_SetScreen(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().SetScreen(p0, p1, p2);
}
MV_DUAL_METHOD(163, SetScreen, w_SetScreen, "设置屏幕分辨率", "SetScreen", "修改主显示器的显示分辨率和色深。", edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"), edk::arg("色深", "颜色位深（如 32）"))

static std::int32_t w_ExitOs(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().ExitOs(p0);
}
MV_DUAL_METHOD(164, ExitOs, w_ExitOs, "系统电源操作保护", "ExitOs", "安全保护接口：防止脚本意外关机或重启（默认返回 0）。", edk::arg("类型", "模式或数据类型编号"))

static std::string w_GetDir(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetDir(p0);
}
MV_DUAL_METHOD(165, GetDir, w_GetDir, "取系统目录", "GetDir", "获取当前目录(0)、系统目录(1)、Windows目录(2)、临时目录(3)或程序目录(4)。", edk::arg("类型", "模式或数据类型编号"))

static std::int32_t w_GetOsType(edk::self<MvHandle> me) {
    return me->get().GetOsType();
}
MV_DUAL_METHOD(166, GetOsType, w_GetOsType, "取操作系统类型", "GetOsType", "返回当前 Windows 版本类型编号（Win10=6，Win11=7）。")

static std::int32_t w_FindWindowEx(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().FindWindowEx(p0, p1, p2);
}
MV_DUAL_METHOD(167, FindWindowEx, w_FindWindowEx, "查找子窗口", "FindWindowEx", "在指定父窗口下按类名与标题查找匹配子窗口句柄。", edk::arg("父窗口句柄", "父窗口句柄（0 表示桌面顶层）"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"))

static std::int32_t w_SetExportDict(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SetExportDict(p0, p1);
}
MV_DUAL_METHOD(168, SetExportDict, w_SetExportDict, "导出字库文件", "SetExportDict", "将指定编号的点阵字库导出保存为兼容文本文件。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("字库文件", "点阵字库文件路径"))

static std::string w_GetCursorShape(edk::self<MvHandle> me) {
    return me->get().GetCursorShape();
}
MV_DUAL_METHOD(169, GetCursorShape, w_GetCursorShape, "取鼠标形状特征", "GetCursorShape", "计算当前系统鼠标光标掩码位图的特征哈希值。")

static std::int32_t w_DownCpu(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().DownCpu(p0, p1);
}
MV_DUAL_METHOD(170, DownCpu, w_DownCpu, "兼容降CPU占用", "DownCpu", "兼容接口：旧版线程降频控制（本版无需干预返回 0）。", edk::arg("类型", "模式或数据类型编号"), edk::arg("倍率", "兼容占位参数"))

static std::string w_GetCursorSpot(edk::self<MvHandle> me) {
    return me->get().GetCursorSpot();
}
MV_DUAL_METHOD(171, GetCursorSpot, w_GetCursorSpot, "取鼠标热点坐标", "GetCursorSpot", "获取当前鼠标光标图标的热点偏移坐标 x,y。")

static std::int32_t w_SendString2(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SendString2(p0, p1);
}
MV_DUAL_METHOD(172, SendString2, w_SendString2, "异步发送文本", "SendString2", "使用 PostMessage WM_CHAR 向目标窗口异步发送字符串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文本", "字符串内容"))

static std::int32_t w_FaqPost(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().FaqPost(p0, p1, p2, p3);
}
MV_DUAL_METHOD(173, FaqPost, w_FaqPost, "兼容异步提交采集", "FaqPost", "兼容接口：旧版答题异步提交（本版安全空操作返回 0）。", edk::arg("服务地址", "兼容占位参数"), edk::arg("句柄", "资源或缓冲句柄"), edk::arg("请求类型", "兼容占位参数"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::string w_FaqFetch(edk::self<MvHandle> me) {
    return me->get().FaqFetch();
}
MV_DUAL_METHOD(174, FaqFetch, w_FaqFetch, "兼容获取提交结果", "FaqFetch", "兼容接口：旧版答题结果拉取（本版返回空文本）。")

static std::string w_FetchWord(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5) {
    return me->get().FetchWord(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(175, FetchWord, w_FetchWord, "提取点阵字模", "FetchWord", "提取区域前景点阵并编码为标准兼容字库条目（11 行列优先格式）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("文字", "对应的文字标签"))

static std::int32_t w_CaptureJpg(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::int32_t p5) {
    return me->get().CaptureJpg(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(176, CaptureJpg, w_CaptureJpg, "截图保存JPG", "CaptureJpg", "截取指定区域并按指定压缩质量（1~100）保存为 JPEG 文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文件路径", "本地文件路径"), edk::arg("质量", "图片压缩质量（1~100）"))

static std::int32_t w_FindStrWithFont(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::string_view p7, std::int32_t p8, std::int32_t p9, edk::byref<std::int32_t> p10, edk::byref<std::int32_t> p11) {
    std::int32_t v10 = p10.get();
    std::int32_t v11 = p11.get();
    auto r = me->get().FindStrWithFont(p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, v10, v11);
    p10.set(v10);
    p11.set(v11);
    return r;
}
MV_DUAL_METHOD(177, FindStrWithFont, w_FindStrWithFont, "指定字体查找文字", "FindStrWithFont", "使用系统字体动态渲染点阵并在区域中查找目标字符串。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("字体名称", "系统字体名称（如 宋体）"), edk::arg("字号", "字体磅值大小"), edk::arg("标志", "操作或状态标志编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindStrWithFontE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::string_view p7, std::int32_t p8, std::int32_t p9) {
    return me->get().FindStrWithFontE(p0, p1, p2, p3, p4, p5, p6, p7, p8, p9);
}
MV_DUAL_METHOD(178, FindStrWithFontE, w_FindStrWithFontE, "指定字体找字简版", "FindStrWithFontE", "使用系统字体动态找字并返回 序号|x|y。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("字体名称", "系统字体名称（如 宋体）"), edk::arg("字号", "字体磅值大小"), edk::arg("标志", "操作或状态标志编号"))

static std::string w_FindStrWithFontEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::string_view p7, std::int32_t p8, std::int32_t p9) {
    return me->get().FindStrWithFontEx(p0, p1, p2, p3, p4, p5, p6, p7, p8, p9);
}
MV_DUAL_METHOD(179, FindStrWithFontEx, w_FindStrWithFontEx, "指定字体找字全部", "FindStrWithFontEx", "使用系统字体动态找字并返回全部命中 序号,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("字体名称", "系统字体名称（如 宋体）"), edk::arg("字号", "字体磅值大小"), edk::arg("标志", "操作或状态标志编号"))

static std::string w_GetDictInfo(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::int32_t p2, std::int32_t p3) {
    return me->get().GetDictInfo(p0, p1, p2, p3);
}
MV_DUAL_METHOD(180, GetDictInfo, w_GetDictInfo, "生成系统字体点阵", "GetDictInfo", "按系统字体、字号和样式渲染文本并生成标准点阵字库条目。", edk::arg("文本", "字符串内容"), edk::arg("字体名称", "系统字体名称（如 宋体）"), edk::arg("字号", "字体磅值大小"), edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_SaveDict(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SaveDict(p0, p1);
}
MV_DUAL_METHOD(181, SaveDict, w_SaveDict, "保存字库文件", "SaveDict", "将指定编号槽位的字库以 GBK 兼容格式保存至文件。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_GetWindowProcessId(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetWindowProcessId(p0);
}
MV_DUAL_METHOD(182, GetWindowProcessId, w_GetWindowProcessId, "取窗口进程ID", "GetWindowProcessId", "返回创建指定窗口的进程 PID。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::string w_GetWindowProcessPath(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetWindowProcessPath(p0);
}
MV_DUAL_METHOD(183, GetWindowProcessPath, w_GetWindowProcessPath, "取窗口进程路径", "GetWindowProcessPath", "返回指定窗口所属可执行程序的完整文件路径。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_LockInput(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().LockInput(p0);
}
MV_DUAL_METHOD(184, LockInput, w_LockInput, "兼容锁定输入设备", "LockInput", "安全边界限制：不全局屏蔽外部输入（本版返回 0）。", edk::arg("锁定标志", "0 解锁，1 锁定"))

static std::string w_GetPicSize(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetPicSize(p0);
}
MV_DUAL_METHOD(185, GetPicSize, w_GetPicSize, "取图片尺寸", "GetPicSize", "返回指定 BMP 图片的宽高字符串（格式：宽,高）。", edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"))

static std::int32_t w_GetID(edk::self<MvHandle> me) {
    return me->get().GetID();
}
MV_DUAL_METHOD(186, GetID, w_GetID, "取对象唯一ID", "GetID", "返回当前机器识图对象实例的唯一递增编号。")

static std::int32_t w_CapturePng(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4) {
    return me->get().CapturePng(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(187, CapturePng, w_CapturePng, "截图保存PNG", "CapturePng", "截取指定区域并保存为 PNG 图片文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_CaptureGif(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::int32_t p5, std::int32_t p6) {
    return me->get().CaptureGif(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(188, CaptureGif, w_CaptureGif, "截图保存GIF", "CaptureGif", "截取指定区域并保存为 GIF 图片文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文件路径", "本地文件路径"), edk::arg("延时毫秒", "延迟或间隔毫秒数"), edk::arg("持续时间", "总时长（毫秒）"))

static std::int32_t w_ImageToBmp(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().ImageToBmp(p0, p1);
}
MV_DUAL_METHOD(189, ImageToBmp, w_ImageToBmp, "图片格式转BMP", "ImageToBmp", "将 PNG/JPG/GIF 等常见格式图片转换为 24 位标准 BMP 文件。", edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("目标BMP", "输出的 BMP 文件路径"))

static std::int32_t w_FindStrFast(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindStrFast(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(190, FindStrFast, w_FindStrFast, "快速查找文字", "FindStrFast", "利用三级列投影哈希索引快速查找区域内目标字符串。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindStrFastEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrFastEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(191, FindStrFastEx, w_FindStrFastEx, "快速找字全部", "FindStrFastEx", "快速查找区域内全部匹配字符串位置，返回 序号,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_FindStrFastE(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().FindStrFastE(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(192, FindStrFastE, w_FindStrFastE, "快速找字简版", "FindStrFastE", "快速查找字符串并返回 序号|x|y。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_EnableDisplayDebug(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableDisplayDebug(p0);
}
MV_DUAL_METHOD(193, EnableDisplayDebug, w_EnableDisplayDebug, "开启截图调试缓存", "EnableDisplayDebug", "控制是否保留最近一次图色操作截图以便保存分析。", edk::arg("调试开关", "0 关闭，1 开启"))

static std::int32_t w_CapturePre(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().CapturePre(p0);
}
MV_DUAL_METHOD(194, CapturePre, w_CapturePre, "保存上次操作截图", "CapturePre", "将最近一次图色/OCR 操作所捕获的画面保存为 BMP 文件。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_RegEx(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().RegEx(p0, p1, p2);
}
MV_DUAL_METHOD(195, RegEx, w_RegEx, "兼容扩展注册", "RegEx", "自用免授权版：直接返回 1 表示就绪。", edk::arg("注册码", "兼容占位参数"), edk::arg("版本", "版本标识文本"), edk::arg("服务器地址", "兼容占位参数"))

static std::string w_GetMachineCode(edk::self<MvHandle> me) {
    return me->get().GetMachineCode();
}
MV_DUAL_METHOD(196, GetMachineCode, w_GetMachineCode, "取本机特征码", "GetMachineCode", "基于本机磁盘卷号与网卡信息生成本地标识摘要。")

static std::int32_t w_SetClipboard(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetClipboard(p0);
}
MV_DUAL_METHOD(197, SetClipboard, w_SetClipboard, "置剪贴板文本", "SetClipboard", "将指定 UTF-8/中文文本写入 Windows 系统剪贴板。", edk::arg("数据", "数据内容、缓冲地址或特征码"))

static std::string w_GetClipboard(edk::self<MvHandle> me) {
    return me->get().GetClipboard();
}
MV_DUAL_METHOD(198, GetClipboard, w_GetClipboard, "取剪贴板文本", "GetClipboard", "从 Windows 系统剪贴板读取当前文本内容。")

static std::int32_t w_GetNowDict(edk::self<MvHandle> me) {
    return me->get().GetNowDict();
}
MV_DUAL_METHOD(199, GetNowDict, w_GetNowDict, "取当前字库编号", "GetNowDict", "返回当前正在使用的点阵字库槽位索引。")

static std::int32_t w_Is64Bit(edk::self<MvHandle> me) {
    return me->get().Is64Bit();
}
MV_DUAL_METHOD(200, Is64Bit, w_Is64Bit, "是否64位系统", "Is64Bit", "检测当前操作系统是否为 64 位架构（是返回 1，否返回 0）。")

static std::int32_t w_GetColorNum(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().GetColorNum(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(201, GetColorNum, w_GetColorNum, "统计颜色数量", "GetColorNum", "统计指定区域内符合颜色描述的像素总数（SSE2 加速）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_EnumWindowByProcess(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2, std::int32_t p3) {
    return me->get().EnumWindowByProcess(p0, p1, p2, p3);
}
MV_DUAL_METHOD(202, EnumWindowByProcess, w_EnumWindowByProcess, "按进程名枚举窗口", "EnumWindowByProcess", "按可执行文件名、标题、类名和过滤条件枚举匹配窗口句柄列表。", edk::arg("进程名", "可执行文件名（如 notepad.exe）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("过滤标志", "窗口过滤位掩码（1标题 2类名 4顶层 8无主 16可见）"))

static std::int32_t w_GetDictCount(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetDictCount(p0);
}
MV_DUAL_METHOD(203, GetDictCount, w_GetDictCount, "取字库条目数", "GetDictCount", "返回指定槽位字库中已加载的字模总个数。", edk::arg("索引", "从 0 开始的索引编号"))

static std::int32_t w_GetLastError(edk::self<MvHandle> me) {
    return me->get().GetLastError();
}
MV_DUAL_METHOD(204, GetLastError, w_GetLastError, "取最后错误码", "GetLastError", "返回最近一次调用产生的错误代码（0 表示正常）。")

static std::string w_GetNetTime(edk::self<MvHandle> me) {
    return me->get().GetNetTime();
}
MV_DUAL_METHOD(205, GetNetTime, w_GetNetTime, "取当前时间文本", "GetNetTime", "返回标准格式 YYYY-MM-DD HH:MM:SS 的时间字符串。")

static std::int32_t w_EnableGetColorByCapture(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().EnableGetColorByCapture(p0);
}
MV_DUAL_METHOD(206, EnableGetColorByCapture, w_EnableGetColorByCapture, "设置取色截图模式", "EnableGetColorByCapture", "控制单点取色是否复用标准截图管线。", edk::arg("启用标志", "0 关闭，1 开启"))

static std::int32_t w_CheckUAC(edk::self<MvHandle> me) {
    return me->get().CheckUAC();
}
MV_DUAL_METHOD(207, CheckUAC, w_CheckUAC, "检测UAC状态", "CheckUAC", "检查系统用户账户控制（UAC）是否处于启用状态。")

static std::int32_t w_SetUAC(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetUAC(p0);
}
MV_DUAL_METHOD(208, SetUAC, w_SetUAC, "兼容设置UAC", "SetUAC", "安全边界限制：不修改系统 UAC 注册表策略（返回 0）。", edk::arg("UAC开关", "兼容占位参数"))

static std::int32_t w_DisableFontSmooth(edk::self<MvHandle> me) {
    return me->get().DisableFontSmooth();
}
MV_DUAL_METHOD(209, DisableFontSmooth, w_DisableFontSmooth, "关闭系统字体平滑", "DisableFontSmooth", "关闭系统级字体边缘平滑（ClearType/抗锯齿）。")

static std::int32_t w_CheckFontSmooth(edk::self<MvHandle> me) {
    return me->get().CheckFontSmooth();
}
MV_DUAL_METHOD(210, CheckFontSmooth, w_CheckFontSmooth, "检测系统字体平滑", "CheckFontSmooth", "检查系统当前是否启用了字体边缘平滑。")

static std::int32_t w_SetDisplayAcceler(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetDisplayAcceler(p0);
}
MV_DUAL_METHOD(211, SetDisplayAcceler, w_SetDisplayAcceler, "兼容设置显卡加速", "SetDisplayAcceler", "兼容接口：旧版显卡加速级别设置（本版返回 0）。", edk::arg("加速级别", "兼容占位参数"))

static std::int32_t w_FindWindowByProcess(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().FindWindowByProcess(p0, p1, p2);
}
MV_DUAL_METHOD(212, FindWindowByProcess, w_FindWindowByProcess, "按进程名查找窗口", "FindWindowByProcess", "按可执行文件名、类名与标题查找首个匹配窗口句柄。", edk::arg("进程名", "可执行文件名（如 notepad.exe）"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"))

static std::int32_t w_FindWindowByProcessId(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().FindWindowByProcessId(p0, p1, p2);
}
MV_DUAL_METHOD(213, FindWindowByProcessId, w_FindWindowByProcessId, "按进程ID查找窗口", "FindWindowByProcessId", "按进程 PID、类名与标题查找首个匹配窗口句柄。", edk::arg("进程ID", "目标进程 PID"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"))

static std::string w_ReadIni(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2) {
    return me->get().ReadIni(p0, p1, p2);
}
MV_DUAL_METHOD(214, ReadIni, w_ReadIni, "读INI配置", "ReadIni", "从标准 INI 文件指定节和键读取配置文本。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_WriteIni(edk::self<MvHandle> me, std::string_view p0, std::string_view p1, std::string_view p2, std::string_view p3) {
    return me->get().WriteIni(p0, p1, p2, p3);
}
MV_DUAL_METHOD(215, WriteIni, w_WriteIni, "写INI配置", "WriteIni", "向标准 INI 文件指定节和键写入配置文本。", edk::arg("节名", "INI 配置节名"), edk::arg("键名", "INI 配置键名"), edk::arg("值", "数值或文本内容"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_RunApp(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().RunApp(p0, p1);
}
MV_DUAL_METHOD(216, RunApp, w_RunApp, "运行外部程序", "RunApp", "启动指定路径的可执行程序或关联文档。", edk::arg("路径", "目录或文件路径"), edk::arg("模式", "操作模式编号"))

static std::int32_t w_delay(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().delay(p0);
}
MV_DUAL_METHOD(217, delay, w_delay, "延时毫秒", "delay", "使当前线程休眠指定的毫秒数。", edk::arg("毫秒数", "等待休眠的毫秒数"))

static std::int32_t w_FindWindowSuper(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::string_view p3, std::int32_t p4, std::int32_t p5) {
    return me->get().FindWindowSuper(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(218, FindWindowSuper, w_FindWindowSuper, "复合条件查找窗口", "FindWindowSuper", "按两组自由组合条件（标题/类名/进程/PID/父窗口/可见性）查找窗口。", edk::arg("条件1内容", "第一组匹配内容"), edk::arg("条件1类型", "第一组匹配字段编号"), edk::arg("条件1方式", "0 模糊匹配，1 精确匹配"), edk::arg("条件2内容", "第二组匹配内容"), edk::arg("条件2类型", "第二组匹配字段编号"), edk::arg("条件2方式", "0 模糊匹配，1 精确匹配"))

static std::string w_ExcludePos(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::int32_t p5) {
    return me->get().ExcludePos(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(219, ExcludePos, w_ExcludePos, "过滤区域内坐标", "ExcludePos", "从坐标结果串中剔除落在指定矩形 [x1,x2)x[y1,y2) 内的条目。", edk::arg("坐标结果串", "待处理的坐标结果字符串"), edk::arg("类型", "模式或数据类型编号"), edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"))

