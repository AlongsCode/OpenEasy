#include "edk/ids.hpp"
#include "edk/form_layout.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

void PushU32(std::vector<std::uint8_t>& buf, std::uint32_t v) {
    for (int i = 0; i < 4; ++i)
        buf.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
}

void PushZStr(std::vector<std::uint8_t>& buf, const char* s) {
    while (*s) buf.push_back(static_cast<std::uint8_t>(*s++));
    buf.push_back(0);
}

void TestIds() {
    using namespace edk::ids;
    assert(IsMenuItemId(0x26000001u));
    assert(!IsMenuItemId(0x16000001u));
    assert(IsFormControlId(0x16000002u));
    assert(IsWindowUnitId(0x06000001u));
    assert(IsWindowAssembly(0x19000001u));
    assert(AssemblyKindOf(0x49000001u) == AssemblyKind::Class);
    assert(ResourceKindOf(0x18000001u) == ResourceKind::Constant);
    assert(ResourceKindOf(0x28000001u) == ResourceKind::Picture);
    assert(ResourceKindOf(0x38000001u) == ResourceKind::Sound);
    assert(IsValidId(0x04000001u));
    assert(!IsValidId(0x04000000u));
    assert(SetLow24(0x16000001u, 0x123u) == 0x16000123u);
}

void TestUnitLayout() {
    using namespace edk::form;
    std::vector<std::uint8_t> rec;
    PushU32(rec, 0x00010001u); // 数据类型
    PushU32(rec, 0x16000099u); // 复制来源组件 ID
    rec.insert(rec.end(), 16, 0);
    PushZStr(rec, "Btn1");
    PushZStr(rec, "MyRemark");
    PushU32(rec, 0xCAFEBABEu); // 运行时窗口句柄槽
    PushU32(rec, 10u);         // 左边
    PushU32(rec, 20u);         // 顶边
    PushU32(rec, 80u);         // 宽度
    PushU32(rec, 30u);         // 高度
    PushU32(rec, 0x12345678u); // 运行时光标槽
    PushU32(rec, 0x06000001u); // 父组件 ID
    PushU32(rec, 2u);          // 子组件数量
    PushU32(rec, 0x16000010u);
    PushU32(rec, 0x16000011u);
    PushU32(rec, 4u);          // 光标数据字节数
    PushU32(rec, 0u);          // 内置光标 0
    PushZStr(rec, "tagA");
    PushU32(rec, 0u);          // 标记后 4 字节保留字
    PushU32(rec, static_cast<std::uint32_t>(UnitFlag::Visible) | static_cast<std::uint32_t>(UnitFlag::OwnerDrawMenu));
    PushU32(rec, 3u);          // 停留顺序
    PushU32(rec, 1u);          // 事件数量
    PushU32(rec, static_cast<std::uint32_t>(-1));
    PushU32(rec, 0x04000042u);
    rec.insert(rec.end(), kUnitReservedTailSize, 0);
    rec.push_back(0xAAu);
    rec.push_back(0xBBu);

    UnitRecordSpans spans{};
    assert(ParseUnitRecordSpans(rec.data(), rec.size(), spans));
    assert(spans.nameLength == 4);
    assert(spans.remarkLength == 8);
    assert(spans.childCount == 2);
    assert(spans.cursorBytes == 4);
    assert(spans.tagLength == 4);
    assert(spans.eventCount == 1);
    assert(spans.propertiesLength == 2);
    assert(rec[spans.propertiesOffset] == 0xAAu && rec[spans.propertiesOffset + 1] == 0xBBu);

    UnitRecordMutView view(rec.data());
    assert(*view.DataTypePtr() == 0x00010001u);
    assert(*view.CloneSourceUnitIdPtr() == 0x16000099u);
    assert(std::strcmp(view.Name(), "Btn1") == 0);
    assert(std::strcmp(view.Remark(), "MyRemark") == 0);
    assert(*view.WindowSlotPtr() == 0xCAFEBABEu);
    assert(*view.LeftPtr() == 10 && *view.TopPtr() == 20 && *view.WidthPtr() == 80 && *view.HeightPtr() == 30);
    assert(*view.CursorSlotPtr() == 0x12345678u);
    assert(*view.ParentIdPtr() == 0x06000001u);
    assert(*view.ChildCountPtr() == 2u);
    assert(std::strcmp(view.Tag(), "tagA") == 0);
    assert(HasUnitFlag(*view.FlagsPtr(), UnitFlag::Visible));
    assert(HasUnitFlag(*view.FlagsPtr(), UnitFlag::OwnerDrawMenu));
    assert(*view.TabIndexPtr() == 3);
    assert(*view.EventCountPtr() == 1u);
    assert(view.EventsPtr()[1] == 0x04000042u);
    assert(view.PropertiesPtr() == rec.data() + spans.propertiesOffset);
}

void TestMenuLayout() {
    using namespace edk::form;
    std::vector<std::uint8_t> rec;
    PushU32(rec, edk::ids::kFormMenuDataType);
    PushU32(rec, 0u);
    rec.insert(rec.end(), 16, 0);
    PushZStr(rec, "MenuExit");
    PushZStr(rec, "");
    PushU32(rec, 1u); // 快捷键 Ctrl+A
    PushU32(rec, 1u); // 缩进层级
    PushU32(rec, static_cast<std::uint32_t>(MenuFlag::Checked));
    PushZStr(rec, "Exit");
    PushU32(rec, 0x04000077u); // 被选择事件处理器 ID
    PushU32(rec, 0x00001111u); // 运行时子菜单句柄槽
    PushU32(rec, 0x00002222u); // 运行时弹出菜单句柄槽
    rec.insert(rec.end(), kMenuTailReservedSize, 0);

    MenuRecordSpans spans{};
    assert(ParseMenuRecordSpans(rec.data(), rec.size(), spans));
    assert(spans.nameLength == 8);
    assert(spans.captionLength == 4);
    assert(spans.tailLength == kMenuTailSize);

    MenuRecordMutView view(rec.data());
    assert(*view.DataTypePtr() == edk::ids::kFormMenuDataType);
    assert(std::strcmp(view.Name(), "MenuExit") == 0);
    assert(*view.HotKeyPtr() == 1u);
    assert(*view.LevelPtr() == 1);
    assert(HasMenuFlag(*view.FlagsPtr(), MenuFlag::Checked));
    assert(std::strcmp(view.Caption(), "Exit") == 0);
    assert(*view.ClickEventHandlerPtr() == 0x04000077u);
    assert(*view.RuntimeSubMenuSlotPtr() == 0x00001111u);
    assert(*view.RuntimePopupMenuSlotPtr() == 0x00002222u);
    assert(view.NextPackedRecord() == rec.data() + rec.size() + sizeof(std::uint32_t));
}

} // namespace

int main() {
    TestIds();
    TestUnitLayout();
    TestMenuLayout();
    std::printf("edk ids & form_layout tests passed!\n");
    return 0;
}
