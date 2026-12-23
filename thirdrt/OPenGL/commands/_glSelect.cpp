#include "../library.hpp"

// 命令 122「进入选择模式」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    easygl::raw(122, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "屏幕横向位置",
        .m_szExplain = "在当前OPenGL所显示的窗口组件中的横向位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "屏幕纵向位置",
        .m_szExplain = "在当前OPenGL所显示的窗口组件中的纵向位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "选择区域宽度",
        .m_szExplain = "需要进行选择的区域的宽度，宽度越大搜索范围越大，计算量也越大。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "选择区域高度",
        .m_szExplain = "需要进行选择的区域的高度，高度越大搜索范围越大，计算量也越大。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "命名图元子程序",
        .m_szExplain = "子程序没有使用参数和返回值。只有在这个子程序中使用与名字栈有关的命令才有效。",
        .m_dtType = abi::sdt_sub_ptr,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "存放选择选择缓存的数组",
        .m_szExplain = "原来的数据将被清除。并重新定义为一维数组。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "进入选择模式",
    .m_szEgName = "glSelect",
    .m_szExplain = "进入选择模式后画出的任何图元都不会显示出来。只有在选择模式下对模型进行命名的操作才有效。成功后将所有在选择区域中包含的命中记录存放在数组参数中。并且返回命中记录的个数。否则清空数组，并且返回0。\r\n\t选择缓存内容的排列规则：\r\n\t\t1.命中级别： 如果为顶级记录，值为1，二级为2，依次类推。\r\n\t\t2.最近距离：只表示在屏幕内的深度，并不对应Z坐标，数值为VC中的 unsigned int 数据类型，需要转换到0~4294967295范围的值。不同的投影方式，会有不同的结果。\r\n\t\t3.最远距离：同上。\r\n\t\t4.名字列表：成员1表示顶级名字，成员2表示二级名字，依次类推，最后一个成员表示命中名字。\r\n\t\t5.如果存在其他命中记录就重复1-4步。",
    .m_shtCategory = 13,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 122, opengl__glSelect,
    implement, command)
