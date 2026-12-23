// consts.cpp — 机器识图支持库常量表（查找方向、拟真鼠标、窗口状态、绑定模式、坐标与内存类型）
#include "common.hpp"

// 查找方向
EDK_DEFINE_CONST_NUM(mvision,  0, "方向_左上到右下", "MV_DIR_TL_BR", 0, "按行从左到右、从上到下扫描")
EDK_DEFINE_CONST_NUM(mvision,  1, "方向_左下到右上", "MV_DIR_BL_TR", 1, "按行从左到右、从下到上扫描")
EDK_DEFINE_CONST_NUM(mvision,  2, "方向_右上到左下", "MV_DIR_TR_BL", 2, "按行从右到左、从上到下扫描")
EDK_DEFINE_CONST_NUM(mvision,  3, "方向_右下到左上", "MV_DIR_BR_TL", 3, "按行从右到左、从下到上扫描")
EDK_DEFINE_CONST_NUM(mvision,  4, "方向_中心向外",   "MV_DIR_CENTER", 4, "找色专用：从区域中心由近及远查找")
EDK_DEFINE_CONST_NUM(mvision,  5, "方向_列优先左上", "MV_DIR_COL_TL", 5, "找色专用：按列从上到下、从左到右扫描")
EDK_DEFINE_CONST_NUM(mvision,  6, "方向_列优先右上", "MV_DIR_COL_TR", 6, "找色专用：按列从上到下、从右到左扫描")
EDK_DEFINE_CONST_NUM(mvision,  7, "方向_列优先左下", "MV_DIR_COL_BL", 7, "找色专用：按列从下到上、从左到右扫描")
EDK_DEFINE_CONST_NUM(mvision,  8, "方向_列优先右下", "MV_DIR_COL_BR", 8, "找色专用：按列从下到上、从右到左扫描")

// 拟真鼠标轨迹模式 (EnableRealMouse)
EDK_DEFINE_CONST_NUM(mvision,  9, "拟真鼠标_关闭",     "MV_MOUSE_OFF",    0, "关闭拟真轨迹，直接移动到目标点")
EDK_DEFINE_CONST_NUM(mvision, 10, "拟真鼠标_直线步进", "MV_MOUSE_LINE",   1, "直线随机步长轨迹")
EDK_DEFINE_CONST_NUM(mvision, 11, "拟真鼠标_随机抖动", "MV_MOUSE_JITTER", 2, "随机偏角逼近轨迹")
EDK_DEFINE_CONST_NUM(mvision, 12, "拟真鼠标_二次曲线", "MV_MOUSE_QUAD",   3, "二次贝塞尔曲线轨迹")
EDK_DEFINE_CONST_NUM(mvision, 13, "拟真鼠标_三次曲线", "MV_MOUSE_CUBIC",  4, "三次贝塞尔曲线轨迹")

// 窗口状态标志 (SetWindowState)
EDK_DEFINE_CONST_NUM(mvision, 14, "窗口状态_关闭",     "MV_WND_CLOSE",    0, "关闭指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 15, "窗口状态_激活",     "MV_WND_ACTIVE",   1, "激活指定窗口到前台")
EDK_DEFINE_CONST_NUM(mvision, 16, "窗口状态_最小化",   "MV_WND_MIN",      3, "最小化指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 17, "窗口状态_最大化",   "MV_WND_MAX",      4, "最大化指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 18, "窗口状态_隐藏",     "MV_WND_HIDE",     6, "隐藏指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 19, "窗口状态_显示",     "MV_WND_SHOW",     7, "显示指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 20, "窗口状态_置顶",     "MV_WND_TOPMOST",  8, "置顶指定窗口")
EDK_DEFINE_CONST_NUM(mvision, 21, "窗口状态_取消置顶", "MV_WND_NOTOP",    9, "取消窗口置顶")
EDK_DEFINE_CONST_NUM(mvision, 22, "窗口状态_恢复激活", "MV_WND_RESTORE", 12, "恢复并激活窗口")

// 绑定显示/输入模式常量
EDK_DEFINE_CONST_TEXT(mvision, 23, "显示模式_前台",     "MV_DISP_NORMAL",  "normal",  "前台屏幕 DC 截图")
EDK_DEFINE_CONST_TEXT(mvision, 24, "显示模式_GDI",      "MV_DISP_GDI",     "gdi",     "窗口 DC 后台截图")
EDK_DEFINE_CONST_TEXT(mvision, 25, "显示模式_GDI2",     "MV_DISP_GDI2",    "gdi2",    "PrintWindow 完整内容后台截图")
EDK_DEFINE_CONST_TEXT(mvision, 26, "显示模式_硬件安全", "MV_DISP_DXSAFE",  "dx",      "安全非注入硬件加速窗口截图（PrintWindow FullContent）")
EDK_DEFINE_CONST_TEXT(mvision, 27, "输入模式_前台",     "MV_IN_NORMAL",    "normal",  "前台 SendInput 模拟键鼠")
EDK_DEFINE_CONST_TEXT(mvision, 28, "输入模式_窗口消息", "MV_IN_WINDOWS",   "windows", "后台窗口消息模式（PostMessage）")

// 坐标集合类型 (ExcludePos / FindNearestPos / SortPosDistance)
EDK_DEFINE_CONST_NUM(mvision, 29, "坐标格式_序号坐标", "MV_POS_IDX_XY",   0, "格式：idx,x,y|idx,x,y（FindPicEx / FindStrEx 返回）")
EDK_DEFINE_CONST_NUM(mvision, 30, "坐标格式_分离坐标", "MV_POS_SPLIT_XY", 1, "格式：x0,x1|y0,y1（FindColorEx / FindMultiColorEx 返回）")
EDK_DEFINE_CONST_NUM(mvision, 31, "坐标格式_文字坐标", "MV_POS_WORD_XY",  2, "格式：word$x$y|...（OcrEx 返回）")
EDK_DEFINE_CONST_NUM(mvision, 32, "坐标格式_名称坐标", "MV_POS_NAME_XY",  3, "格式：name,x,y|...（FindPicExS / FindStrExS 返回）")

// 内存读取整数类型 (ReadInt / ReadIntAddr / FindInt)
EDK_DEFINE_CONST_NUM(mvision, 33, "内存类型_有符号32位", "MV_MEM_I32", 0, "32 位有符号整数")
EDK_DEFINE_CONST_NUM(mvision, 34, "内存类型_有符号16位", "MV_MEM_I16", 1, "16 位有符号整数")
EDK_DEFINE_CONST_NUM(mvision, 35, "内存类型_字节8位",    "MV_MEM_U8",  2, "8 位无符号字节")
EDK_DEFINE_CONST_NUM(mvision, 36, "内存类型_有符号64位", "MV_MEM_I64", 3, "64 位有符号整数")
EDK_DEFINE_CONST_NUM(mvision, 37, "内存类型_无符号32位", "MV_MEM_U32", 4, "32 位无符号整数")
EDK_DEFINE_CONST_NUM(mvision, 38, "内存类型_无符号16位", "MV_MEM_U16", 5, "16 位无符号整数")
