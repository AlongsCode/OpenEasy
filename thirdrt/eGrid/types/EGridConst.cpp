#include "../library.hpp"

// 类型 1「表格常量」
namespace {

constexpr std::array elements{
    edk::enum_item("行斑马线", "RowLine", 1, nullptr),
    edk::enum_item("列斑马线", "ColumnLine", 2, nullptr),
    edk::enum_item("左对齐", "LeftAlign", 1, nullptr),
    edk::enum_item("居中对齐", "CenterAlign", 2, nullptr),
    edk::enum_item("右对齐", "RightAlign", 3, nullptr),
    edk::enum_item("文本型", "TextType", 1, nullptr),
    edk::enum_item("数值型", "NumericType", 2, nullptr),
    edk::enum_item("日期型", "DateType", 3, nullptr),
    edk::enum_item("列表型", "ComboType", 4, "允许用户在下拉列表中选择已有文本，也允许用户输入新的内容"),
    edk::enum_item("选择型", "CheckType", 5, nullptr),
    edk::enum_item("图片型", "PhotoType", 6, nullptr),
    edk::enum_item("货币型", "MoneyType", 7, nullptr),
    edk::enum_item("不可编辑列表型", "NonEditableComboType", 8, "只允许用户在下拉列表中选择已有文本，不允许用户输入新的内容"),
    edk::enum_item("长日期格式", "LongDate", 1, nullptr),
    edk::enum_item("短日期格式1", "ShortDate1", 2, nullptr),
    edk::enum_item("短日期格式2", "ShortDate2", 3, nullptr),
    edk::enum_item("短日期格式3", "ShortDate3", 4, nullptr),
    edk::enum_item("美式格式1", "USDate1", 5, nullptr),
    edk::enum_item("美式格式2", "USDate2", 6, nullptr),
    edk::enum_item("美式格式3", "USDate3", 7, nullptr),
    edk::enum_item("美式格式4", "USDate4", 8, nullptr),
    edk::enum_item("人民币", "RMB", 1, nullptr),
    edk::enum_item("美元", "Dollar", 2, nullptr),
    edk::enum_item("欧元", "Euro", 3, nullptr),
    edk::enum_item("英镑", "Pound", 4, nullptr),
    edk::enum_item("自定义货币", "Custom", 5, nullptr),
    edk::enum_item("平铺", "Tile", 1, nullptr),
    edk::enum_item("拉伸", "Stretch", 2, nullptr),
    edk::enum_item("居中", "Center", 3, nullptr),
    edk::enum_item("左上角", "LeftTop", 4, nullptr),
    edk::enum_item("适合大小", "GoodSize", 5, nullptr),
    edk::enum_item("加", "Add", 1, nullptr),
    edk::enum_item("减", "Dec", 2, nullptr),
    edk::enum_item("乘", "Mul", 3, nullptr),
    edk::enum_item("除", "Div", 4, nullptr),
    edk::enum_item("单斜线", "SingleLine", 1, nullptr),
    edk::enum_item("双斜线", "DoubleLine", 2, nullptr),
    edk::enum_item("交叉线", "CrossLine", 3, nullptr),
    edk::enum_item("左边距", "LeftMargin", 1, nullptr),
    edk::enum_item("右边距", "RightMargin", 2, nullptr),
    edk::enum_item("上边距", "TopMargin", 3, nullptr),
    edk::enum_item("下边距", "BottomMargin", 4, nullptr),
    edk::enum_item("页眉", "HeaderHeight", 5, nullptr),
    edk::enum_item("页脚", "FooterHeight", 6, nullptr),
    edk::enum_item("表头与表格间隔", "Space", 7, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(eGrid, 1,
    "表格常量", "EGridConst", "提供表格支持库中所要使用的常量枚举值", elements)
