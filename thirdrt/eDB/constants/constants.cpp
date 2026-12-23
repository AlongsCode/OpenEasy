#include "../library.hpp"

EDK_DEFINE_CONST_NUM(eDB, 0,
    "未知权限", "ModeUnknown", 0.0, "表明权限尚未设置或无法确定");
EDK_DEFINE_CONST_NUM(eDB, 1,
    "只读权限", "ModeRead", 1.0, "表明访问权限为只读");
EDK_DEFINE_CONST_NUM(eDB, 2,
    "只写权限", "ModeWrite", 2.0, "表明访问权限为只写");
EDK_DEFINE_CONST_NUM(eDB, 3,
    "读写权限", "ModeReadWrite", 3.0, "表明访问权限为读或写");
EDK_DEFINE_CONST_NUM(eDB, 4,
    "独占读权限", "ModeShareDenyRead", 4.0, "防止其他用户使用读权限打开连接");
EDK_DEFINE_CONST_NUM(eDB, 5,
    "独占写权限", "ModeShareDenyWrite", 8.0, "防止其他用户使用写权限打开连接");
EDK_DEFINE_CONST_NUM(eDB, 6,
    "独占权限", "ModeShareExclusive", 12.0, "防止其他用户使用任何权限打开连接");
EDK_DEFINE_CONST_NUM(eDB, 7,
    "共享权限", "ModeShareDenyNone", 16.0, "不拒绝其他任何用户使用任何权限打开连接");
EDK_DEFINE_CONST_NUM(eDB, 8,
    "SQL语句", "CmdSQL", 1.0, "指示命令文本为SQL语句。参见“记录集.打开()”。");
EDK_DEFINE_CONST_NUM(eDB, 9,
    "数据表名", "CmdTableName", 2.0, "指示命令文本为数据表名，系统将自动生成SQL语句查询返回该表中的所有行。参见“记录集.打开()”。");
EDK_DEFINE_CONST_NUM(eDB, 10,
    "删除当前记录", "AffectCurrent", 1.0, nullptr);
EDK_DEFINE_CONST_NUM(eDB, 11,
    "删除全部记录", "AffectAll", 3.0, nullptr);
EDK_DEFINE_CONST_NUM(eDB, 12,
    "字段被延迟", "FldMayDefer", 2.0, "指示字段被延迟, 即不从拥有整个记录的数据源检索字段值, 仅在显式访问这些字段时才进行检索");
EDK_DEFINE_CONST_NUM(eDB, 13,
    "字段可写入", "FldUpdatable", 4.0, "指示可以写入该字段");
EDK_DEFINE_CONST_NUM(eDB, 14,
    "写入无法确定", "FldUnknownUpdatable", 8.0, "指示提供者无法确定是否可以写入该字段");
EDK_DEFINE_CONST_NUM(eDB, 15,
    "定长数据", "FldFixed", 16.0, "指示该字段包含定长数据");
EDK_DEFINE_CONST_NUM(eDB, 16,
    "允许空值", "FldIsNullable", 32.0, "指示该字段接受 Null 值");
EDK_DEFINE_CONST_NUM(eDB, 17,
    "可以读空值", "FldMayBeNull", 64.0, "指示可以从该字段读取 Null 值");
EDK_DEFINE_CONST_NUM(eDB, 18,
    "二进制类型", "FldLong", 128.0, "指示该字段为长二进制字段。例如: 可以保存图像文件");
EDK_DEFINE_CONST_NUM(eDB, 19,
    "持久标识符", "FldRowID", 256.0, "指示字段包含持久的行标识符, 该标识符无法被写入,并且除了对行进行标识(如记录号、唯一标识符等)外不存在有意义的值");
EDK_DEFINE_CONST_NUM(eDB, 20,
    "包含标记", "FldRowVersion", 512.0, "指示该字段包含用来跟踪更新的某种时间或日期标记");
EDK_DEFINE_CONST_NUM(eDB, 21,
    "字段被缓存", "FldCacheDeferred", 4096.0, "指示提供者缓存了字段值, 并已完成随后对缓存的读取");
EDK_DEFINE_CONST_NUM(eDB, 22,
    "超长整数字段", "BigInt", 20.0, "8字节带符号的整数");
EDK_DEFINE_CONST_NUM(eDB, 23,
    "二进制字段", "Binary", 128.0, "二进制值");
EDK_DEFINE_CONST_NUM(eDB, 24,
    "逻辑型字段", "Boolean", 11.0, "布尔型值");
EDK_DEFINE_CONST_NUM(eDB, 25,
    "宽文本字段1", "BSTR", 8.0, "以零字符结尾的 Unicode 字符串");
EDK_DEFINE_CONST_NUM(eDB, 26,
    "字符型字段", "Char", 129.0, "字符串值 (ASCII)");
EDK_DEFINE_CONST_NUM(eDB, 27,
    "货币型字段", "Currency", 6.0, "货币值.货币数字的小数点位置固定、小数点右侧有四位数字。该值保存为 8 字节范围为10,000 的带符号整型值");
EDK_DEFINE_CONST_NUM(eDB, 28,
    "日期型字段", "Date", 7.0, "日期值。日期按双精度型数值来保存，数字全部表示从 1899 年 12 月 30 开始的日期数。小数部分是一天当中的片段时间");
EDK_DEFINE_CONST_NUM(eDB, 29,
    "数据库日期型字段", "DBDate", 133.0, "日期值。日期按 yyyymmdd 的方式保存");
EDK_DEFINE_CONST_NUM(eDB, 30,
    "时间型字段", "DBTime", 134.0, "时间值 (hhmmss)");
EDK_DEFINE_CONST_NUM(eDB, 31,
    "时间戳字段", "DBTimeStamp", 135.0, "时间戳 (yyyymmddhhmmss 加 10 亿分之一的小数)");
EDK_DEFINE_CONST_NUM(eDB, 32,
    "数值型字段", "Decimal", 14.0, "具有固定精度和范围的精确数值");
EDK_DEFINE_CONST_NUM(eDB, 33,
    "双精度字段", "Double", 5.0, "双精度浮点值");
EDK_DEFINE_CONST_NUM(eDB, 34,
    "空白型字段", "Empty", 0.0, "未指定值");
EDK_DEFINE_CONST_NUM(eDB, 35,
    "错误码字段", "Error", 10.0, "32位错误代码");
EDK_DEFINE_CONST_NUM(eDB, 36,
    "标识型字段", "GUID", 72.0, "全局唯一的标识符 (GUID)");
EDK_DEFINE_CONST_NUM(eDB, 37,
    "IDispatch字段", "IDispatch", 9.0, "OLE 对象上 Idispatch 接口的指针");
EDK_DEFINE_CONST_NUM(eDB, 38,
    "整数型字段", "Integer", 3.0, "4 字节的带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 39,
    "IUnknown字段", "IUnknown", 13.0, "OLE 对象上 IUnknown 接口的指针");
EDK_DEFINE_CONST_NUM(eDB, 40,
    "超变长二进制字段", "LongVarBinary", 205.0, "超长的可变长度二进制值");
EDK_DEFINE_CONST_NUM(eDB, 41,
    "超变长文本字段", "LongVarChar", 201.0, "超长的可变长度字符串值");
EDK_DEFINE_CONST_NUM(eDB, 42,
    "超变长宽文本字段", "LongVarWChar", 203.0, "宽字符的长字符串值");
EDK_DEFINE_CONST_NUM(eDB, 43,
    "数字型字段", "Numeric", 131.0, "具有固定精度和范围的精确数字值");
EDK_DEFINE_CONST_NUM(eDB, 44,
    "单精度字段", "Single", 4.0, "单精度浮点值");
EDK_DEFINE_CONST_NUM(eDB, 45,
    "短整数字段", "SmallInt", 2.0, "2 字节带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 46,
    "有符号字节字段", "TinyInt", 16.0, "1 字节带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 47,
    "无符号超长整数字段", "UnsignedBigInt", 21.0, "8 字节不带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 48,
    "无符号整数字段", "UnsignedInt", 19.0, "4 字节不带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 49,
    "无符号短整数字段", "UnsignedSmallInt", 18.0, "2 字节不带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 50,
    "字节型字段", "UnsignedTinyInt", 17.0, "1字节不带符号整型");
EDK_DEFINE_CONST_NUM(eDB, 51,
    "自定义型字段", "UserDefined", 132.0, "用户自定义数据类型字段");
EDK_DEFINE_CONST_NUM(eDB, 52,
    "变长二进制字段", "VarBinary", 204.0, nullptr);
EDK_DEFINE_CONST_NUM(eDB, 53,
    "变长文本字段", "VarChar", 200.0, nullptr);
EDK_DEFINE_CONST_NUM(eDB, 54,
    "变体型字段", "Variant", 12.0, "自动变体型");
EDK_DEFINE_CONST_NUM(eDB, 55,
    "变长宽文本字段", "VarWChar", 202.0, "以零字符结尾的可变长 Unicode 字符串");
EDK_DEFINE_CONST_NUM(eDB, 56,
    "宽文本字段2", "WChar", 130.0, "以零字符结尾的 Unicode 字符串");
EDK_DEFINE_CONST_NUM(eDB, 57,
    "正向搜索", "SearchForward", 1.0, "向前搜索。");
EDK_DEFINE_CONST_NUM(eDB, 58,
    "反向搜索", "SearchBackward", -1.0, "向后搜索。");
EDK_DEFINE_CONST_NUM(eDB, 59,
    "无游标", "SearchForward", 1.0, "向前搜索。");
EDK_DEFINE_CONST_NUM(eDB, 60,
    "服务器端游标", "SearchBackward", 2.0, "向后搜索。");
EDK_DEFINE_CONST_NUM(eDB, 61,
    "客户端游标", "SearchBackward", 3.0, "向后搜索。");
EDK_DEFINE_CONST_NUM(eDB, 62,
    "存储过程", "CmdStoredProc", 4.0, "指示命令文本为存储过程调用语句。参见“记录集.打开()”。");
EDK_DEFINE_CONST_NUM(eDB, 63,
    "持久文件名", "CmdPersistFile", 256.0, "指示命令文本为持久文件完整路径文件名，如：用“记录集.保存到XML()”生成的XML文件，或用“记录集.保存到ADTG()”生成的ADTG文件。参见“记录集.打开()”。");
