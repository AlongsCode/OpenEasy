#include "project.h"
#include "records.h"

namespace {
constexpr edk::library_meta metadata{
    .name = "易工程支持库",
    .guid = "de964e0574534879977a0e3ce2da0f9c",
    .explain = "读写原版 GBK 易语言源码工程，编辑程序集、窗口和组件。保存时丢弃未知段和扩展段。",
    .author = "OpenEasy contributors",
    .depend_libs = "ole32.lib\0"
};
constexpr auto categories = edk::categories("易工程", "记录与窗口", "程序集源码");
constexpr auto assemblyArg = edk::arg("程序集索引", "程序集表中从 0 开始的索引。");
constexpr auto directoryArg = edk::arg("支持库目录", "解析命令与数据类型所需的支持库目录。");
using edk::arg;
constexpr auto projectArg = arg("工程编号", "打开易工程返回的工程编号。");
constexpr auto tableArg = arg("表名", "工程表名称，例如段、程序集、子程序、窗口或组件。");
constexpr auto parentArg = arg("父索引", "父表记录索引，从 0 开始。无父表时填 0。");
constexpr auto indexArg = arg("索引", "当前记录在表中的位置，从 0 开始。");
constexpr auto fieldArg = arg("字段", "记录字段，例如名称或编号。");
constexpr auto formArg = arg("窗口索引", "工程窗口表索引，从 0 开始。");
}

#define COMMAND(slot, fn, name, help, category, ...) \
    EDK_DEFINE_CMD_OS(eproject, slot, edk::abi::os_win, fn, name, help, category, __VA_ARGS__)

COMMAND(0, openProject, "打开易工程", "打开未加密的 GBK 源码工程。返回工程编号，失败返回 0。", 1,
        arg("路径", "原版 .e 文件路径，传空文本新建带启动窗口的工程。"))
COMMAND(1, closeProject, "关闭易工程", "关闭工程，放弃未保存的修改。", 1, projectArg)
COMMAND(2, saveProject, "保存易工程", "保存为 GBK 源码工程。丢弃原版 17 种段以外的所有段。", 1, projectArg, arg("路径"))
COMMAND(3, lastProjectError, "取工程错误", "取上次工程操作的错误说明。", 1)
COMMAND(4, projectHeader, "取工程头信息", "取上次尝试打开的系统信息，字符集不符时仍可查询。无法读取时返回 0。", 1,
        arg("字段", "字符集、主版本、次版本、源码主版本、源码次版本。GBK 的字符集编号为 1。"))
COMMAND(5, assemblySource, "取程序集源码", "返回指定程序集的源码。", 3, projectArg, assemblyArg, directoryArg)

#define RECORD_COMMAND(slot, fn, name, help, ...) \
    COMMAND(slot, fn, name, help, 2, projectArg, __VA_ARGS__)

RECORD_COMMAND(6, recordCount, "取工程记录数", "返回指定表的记录数。", tableArg, parentArg)
RECORD_COMMAND(7, recordNumber, "取工程数值", "取工程记录的整数值，编号保持原始 32 位数据。", tableArg, parentArg, indexArg, fieldArg)
RECORD_COMMAND(8, recordText, "取工程文本", "按工程字符集解码，返回指定字段的文本。", tableArg, parentArg, indexArg, fieldArg)
RECORD_COMMAND(9, recordData, "取工程数据", "取段体、组件属性、子程序代码等二进制字段。", tableArg, parentArg, indexArg, fieldArg)
RECORD_COMMAND(10, updateProjectUnit, "更新工程组件", "修改组件的位置和尺寸，按需写入支持库生成的属性数据。",
               formArg, arg("组件索引", "包含窗口根单元，从 0 开始。"),
               arg("左边"), arg("顶边"), arg("宽度"), arg("高度"), arg("属性"),
               arg("修改属性", "为假时保留原始属性，适用于仅修改位置或尺寸。"))
RECORD_COMMAND(11, addProjectUnit, "增加工程组件", "在指定窗口新增直属组件，返回组件索引，失败返回 -1。",
               formArg, arg("库索引", "工程支持库表中的索引，从 0 开始。"),
               arg("类型索引", "库内的类型索引，从 0 开始。"), arg("名称"))
RECORD_COMMAND(12, addProjectForm, "增加工程窗口", "创建根单元、窗体和关联的窗口程序集。返回窗口索引，失败返回 -1。",
               arg("名称"))
RECORD_COMMAND(13, addProjectLibrary, "增加工程支持库", "按标识查找或追加支持库描述符，返回库索引，失败返回 -1。",
               arg("文件名"), arg("标识"), arg("名称"), arg("主版本"), arg("次版本"))
#undef RECORD_COMMAND

COMMAND(14, updateSource, "更新程序集源码", "解析并更新指定程序集。失败时调用取工程错误查看原因。", 3,
        projectArg, assemblyArg, arg("源码"), directoryArg)
#undef COMMAND

EDK_AUTO_LIBRARY(eproject, metadata, categories, nullptr)
