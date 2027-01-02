#include "../components.hpp"
#include "../list_view/properties.hpp"
#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include <ole2.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern "C" abi::notify_ret_t EDK_WINAPI iext_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);
extern "C" void EDK_CDECL iext_fnLVInsert(abi::mdata_inf*, int, abi::mdata_inf*);
extern "C" void EDK_CDECL iext_fnLVGetCount(abi::mdata_inf*, int, abi::mdata_inf*);

namespace {
void check(bool ok, const char* label) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
#define CHECK(expr) check(!!(expr), #expr)

abi::lib_info* open_library(const wchar_t* path) {
    auto module = LoadLibraryW(path);
    CHECK(module);
    auto get = reinterpret_cast<abi::lib_info*(EDK_WINAPI*)()>(GetProcAddress(module, "GetNewInf"));
    CHECK(get);
    return get();
}

abi::pfn_notify_lib_t core;
abi::hunit_t unit;
abi::pfn_get_property_data_t get_property;
int events[9]{};
int destroyed = 0;
std::string edited;
bool allow_edit = false;

abi::notify_ret_t EDK_WINAPI host(abi::NotifySys msg, abi::notify_param_t p1, abi::notify_param_t p2) {
    switch (msg) {
    case abi::NotifySys::NasCreateCwndObjectFromHwnd:
    case abi::NotifySys::NasGetHwndOfCwndObject:
        return core(static_cast<abi::NotifyLib>(msg), p1, p2);
    case abi::NotifySys::NrsGetAndCheckUnitPtr:
        CHECK(p1 == 11 && p2 == 22);
        return unit;
    case abi::NotifySys::NrsMalloc: return reinterpret_cast<UINT_PTR>(std::malloc(p1));
    case abi::NotifySys::NrsMfree: std::free(reinterpret_cast<void*>(p1)); return 0;
    case abi::NotifySys::NrsUnitDestroied: ++destroyed; return 1;
    case abi::NotifySys::NrsRuntimeErr: check(false, reinterpret_cast<const char*>(p1)); break;
    case abi::NotifySys::NrsEventNotify: {
        auto& e = *reinterpret_cast<abi::event_notify*>(p1);
        if (e.m_nEventIndex < 0) return 0;
        CHECK(e.m_dwFormId == 11 && e.m_dwUnitId == 22 && e.m_nEventIndex < 9);
        ++events[e.m_nEventIndex];
        if (e.m_nEventIndex == 6 || e.m_nEventIndex == 7) {
            if (e.m_nEventIndex == 7) {
                abi::unit_property_value value{};
                CHECK(get_property(unit, static_cast<int>(iext::list_view::Property::EditingText), &value));
                edited = value.m_szText;
            }
            e.m_blHasRetVal = 1;
            e.m_nRetVal = allow_edit ? 1 : 0;
        }
        return 1;
    }
    default: return 0;
    }
    return 0;
}

abi::mdata_inf integer(int n) { abi::mdata_inf v{}; v.m_int = n; v.m_dtDataType = abi::sdt_int; return v; }
abi::mdata_inf text(const char* s) { abi::mdata_inf v{}; v.m_pText = const_cast<char*>(s); v.m_dtDataType = abi::sdt_text; return v; }

abi::mdata_inf invoke(abi::pfn_execute_cmd_t fn, std::initializer_list<abi::mdata_inf> args) {
    abi::mdata_inf receiver{};
    receiver.m_unit = {11, 22};
    std::vector<abi::mdata_inf> params{receiver};
    params.insert(params.end(), args);
    abi::mdata_inf ret{};
    CHECK(fn);
    fn(&ret, static_cast<int>(params.size()), params.data());
    return ret;
}
std::string take_text(abi::mdata_inf result) {
    CHECK(result.m_pText);
    std::string s(result.m_pText);
    std::free(result.m_pText);
    return s;
}

std::vector<abi::byte_t> snapshot(HGLOBAL block) {
    CHECK(block);
    auto data = static_cast<const abi::byte_t*>(GlobalLock(block));
    CHECK(data);
    std::vector<abi::byte_t> bytes(data, data + GlobalSize(block));
    GlobalUnlock(block);
    GlobalFree(block);
    return bytes;
}

// 独立构造 VC6 版属性流，在尾部放两个报表列及带提示的一行两列。
std::vector<abi::byte_t> fixture(int view = 3, int sort = 0) {
    std::vector<abi::byte_t> out;
    auto number = [&](int n) {
        auto bytes = reinterpret_cast<const abi::byte_t*>(&n);
        out.insert(out.end(), bytes, bytes + 4);
    };
    auto str = [&](const char* s) { out.insert(out.end(), s, s + std::strlen(s) + 1); };
    auto blob = [&](auto write) {
        auto at = out.size();
        number(0);
        write();
        int size = static_cast<int>(out.size() - at - 4);
        std::memcpy(out.data() + at, &size, 4);
    };
    for (int n : {1, 1, 0, 0xffffff, 0xffffff, view, 0, 1, 1, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, sort, 1, 0, 0, -1, 1}) number(n);
    number(0); number(0); number(0);
    blob([&] {
        for (auto title : {"First", "Second"}) {
            out.push_back(0); number(-1); number(0); number(80); str(title);
        }
    });
    number(0);
    blob([&] {
        for (auto sub : {0, 1}) {
            out.push_back(static_cast<abi::byte_t>(sub));
            number(-1); number(-1); number(0); number(42);
            str(sub ? "child" : "seed"); str(sub ? "" : "old tooltip");
        }
    });
    return out;
}

void EDK_WINAPI upper(char* s, abi::dword_t, std::intptr_t) {
    for (; *s; ++s) if (*s >= 'a' && *s <= 'z') *s -= 'a' - 'A';
}

void exercise(abi::lib_info* lib, HWND parent, abi::lib_info* original) {
    CHECK(lib->m_nDataTypeCount == 5 && lib->m_nCmdCount == 93);
    auto& type = lib->m_pDataType[3];
    CHECK(std::string_view(type.m_szEgName) == "ListView");
    CHECK(type.m_nPropertyCount == 45 && type.m_nCmdCount == 38 && type.m_nEventCount == 9);
    for (int i = 0; i < 35; ++i) CHECK(type.m_pnCmdsIndex[i] == i + 48);
    for (int i = 0; i < 3; ++i) CHECK(type.m_pnCmdsIndex[35 + i] == 90 + i);
    auto create = abi::GetInterface<abi::pfn_create_unit_t>(&type, abi::InterfaceId::CreateUnit);
    auto save = abi::GetInterface<abi::pfn_get_all_property_data_t>(&type, abi::InterfaceId::GetAllPropertyData);
    auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(&type, abi::InterfaceId::NotifyPropertyChanged);
    auto convert = abi::GetInterface<abi::pfn_lang_cnv_t>(&type, abi::InterfaceId::LangCnv);
    get_property = abi::GetInterface<abi::pfn_get_property_data_t>(&type, abi::InterfaceId::GetPropertyData);
    CHECK(create && save && change && convert && get_property);

    auto old = fixture();
    auto make = [&](auto* data, int size) {
        return create(data, size, WS_VISIBLE, parent, 123, nullptr, 0, 0, 320, 180, 11, 22, nullptr, 0);
    };
    CHECK(!make(old.data(), static_cast<int>(old.size()) - 1));
    unit = make(old.data(), static_cast<int>(old.size()));
    CHECK(unit);
    auto window = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    CHECK(IsWindowUnicode(window));
    auto saved = snapshot(save(unit));
    // 版本 2/3 保持原有布局，只在末尾追加字段（3+2 个整型）。
    CHECK(saved.size() == old.size() + 20);
    CHECK(*reinterpret_cast<const std::uint32_t*>(saved.data()) == 3);
    CHECK(std::equal(old.begin() + 4, old.end(), saved.begin() + 4));
    if (original) {
        auto legacy_convert = abi::GetInterface<abi::pfn_lang_cnv_t>(&original->m_pDataType[3], abi::InterfaceId::LangCnv);
        CHECK(legacy_convert);
        int length = static_cast<int>(old.size());
        auto rewritten = snapshot(legacy_convert(old.data(), &length, upper, 0));
        CHECK(length == static_cast<int>(old.size()));
        int modern_length = static_cast<int>(old.size());
        auto modern = snapshot(convert(old.data(), &modern_length, upper, 0));
        CHECK(std::equal(rewritten.begin() + 4, rewritten.end(), modern.begin() + 4));
        old.assign(rewritten.begin(), rewritten.begin() + length);
    }
    auto call = [&](int id, std::initializer_list<abi::mdata_inf> args = {}) { return invoke(lib->m_pCmdsFunc[id], args); };
    CHECK(call(79).m_int == 2 && call(63).m_int == 1);
    CHECK(take_text(call(48, {integer(0), integer(1)})) == "child");
    CHECK(call(52, {integer(0)}).m_int == 42);
    auto label = edk::os::from_wide(L"中文标题 🧪");
    CHECK(call(64, {{}, text(label.c_str()), {}, {}, {}, integer(99)}).m_int == 1);
    CHECK(take_text(call(48, {integer(1)})) == label);
    call(53, {integer(1), integer(1), text("detail")});
    CHECK(call(67, {text("det"), {}, integer(0), integer(-1)}).m_int == 1);
    call(57, {integer(1), integer(101)});
    CHECK(call(68, {{}, integer(101)}).m_int == 1);
    call(54, {integer(1), {}, integer(3)});
    CHECK(call(49, {integer(1)}).m_int == 3);
    call(55, {integer(1), integer(1)});
    CHECK(call(50, {integer(1)}).m_int == 1 && events[8] == 0);
    call(56, {integer(1), integer(2)});
    CHECK(call(51, {integer(1)}).m_int == 2);
    call(61, {integer(1)});
    CHECK(call(59).m_int == 1 && call(60, {integer(1)}).m_bool);
    auto selection = static_cast<int*>(call(58).m_pAryData);
    CHECK(selection && selection[0] == 1 && selection[1] == 1 && selection[2] == 1);
    std::free(selection);
    call(62, {integer(1)});
    CHECK(call(59).m_int == 0);
    call(69, {integer(1)});
    call(70);
    CHECK(call(80, {{}, text("Extra"), integer(77), integer(2), integer(2), integer(1)}).m_int == 2);
    CHECK(take_text(call(71, {integer(2)})) == "Extra" && call(72, {integer(2)}).m_int == 2);
    CHECK(call(73, {integer(2)}).m_int == 77 && call(74, {integer(2)}).m_int == 2 && call(75, {integer(2)}).m_bool);
    call(76, {integer(2), text(label.c_str())});
    CHECK(take_text(call(71, {integer(2)})) == label);
    call(77, {integer(2), integer(88)});
    call(78, {integer(2), integer(4)});
    CHECK(call(73, {integer(2)}).m_int == 88 && call(74, {integer(2)}).m_int == 4);
    call(81, {integer(2)});
    CHECK(call(79).m_int == 2);
    call(82, {integer(1)});

    NMLISTVIEW notify{};
    notify.hdr.hwndFrom = window;
    notify.uNewState = LVIS_FOCUSED;
    for (auto code : {LVN_ITEMCHANGED, LVN_ITEMACTIVATE, LVN_COLUMNCLICK, LVN_HOTTRACK, NM_CLICK, NM_RCLICK}) {
        notify.hdr.code = code;
        SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&notify));
    }
    NMLVDISPINFOW edit{};
    edit.hdr.hwndFrom = window;
    edit.hdr.code = LVN_BEGINLABELEDITW;
    CHECK(SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&edit)) == TRUE);
    edit.hdr.code = LVN_ENDLABELEDITW;
    edit.item.pszText = const_cast<wchar_t*>(L"草稿");
    CHECK(!SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&edit)));
    CHECK(edited == edk::os::from_wide(L"草稿"));
    for (int i = 0; i < 8; ++i) CHECK(events[i] > 0);

    LVITEMW focus{};
    focus.stateMask = LVIS_FOCUSED;
    focus.state = LVIS_FOCUSED;
    SendMessageW(window, LVM_SETITEMSTATE, 1, reinterpret_cast<LPARAM>(&focus));
    SendMessageW(window, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(window, WM_CHAR, VK_SPACE, 0);
    CHECK(events[8] == 1);

    abi::unit_property_value value{};
    value.m_clr = RGB(1, 2, 3);
    CHECK(!change(unit, 1, &value, nullptr));
    CHECK(get_property(unit, 1, &value) && value.m_clr == RGB(1, 2, 3));
    using iext::list_view::Property;
    static_assert(static_cast<int>(Property::Current) == 27);
    static_assert(static_cast<int>(Property::Items) == 29);
    static_assert(static_cast<int>(Property::EditingText) == 30);
    static_assert(static_cast<int>(Property::DoubleClickEdit) == 31);
    static_assert(static_cast<int>(Property::EditColumn) == 36);
    for (int i = 0; i <= 36; ++i) CHECK(get_property(unit, i, &value));
    CHECK(!get_property(unit, 37, &value));
    value.m_int = 2;
    CHECK(!change(unit, static_cast<int>(Property::EditColumn), &value, nullptr));
    CHECK(get_property(unit, static_cast<int>(Property::EditColumn), &value) && value.m_int == -1);

    LOGFONTA font{};
    font.lfHeight = -19;
    font.lfWeight = FW_BOLD;
    strcpy_s(font.lfFaceName, "Arial");
    value.m_data = {reinterpret_cast<abi::byte_t*>(&font), sizeof(font)};
    CHECK(!change(unit, 4, &value, nullptr));
    LOGFONTW actual{};
    CHECK(GetObjectW(reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)), sizeof(actual), &actual));
    CHECK(actual.lfHeight == -19 && actual.lfWeight == FW_BOLD);

    IStream* stream{};
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)));
    auto images = ImageList_Create(16, 16, ILC_COLOR32, 1, 1);
    CHECK(images && ImageList_SetImageCount(images, 1) && ImageList_Write(images, stream));
    ImageList_Destroy(images);
    STATSTG stat{};
    CHECK(SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)));
    std::vector<abi::byte_t> bytes{0x4d, 0x49, 0x54, 0x4c, 0xff, 0xff, 0xff, 0xff};
    bytes.resize(8 + stat.cbSize.LowPart);
    CHECK(SUCCEEDED(stream->Seek({}, STREAM_SEEK_SET, nullptr)));
    ULONG count{};
    CHECK(SUCCEEDED(stream->Read(bytes.data() + 8, stat.cbSize.LowPart, &count)) && count == stat.cbSize.LowPart);
    stream->Release();
    auto check_images = ListView_GetImageList(window, LVSIL_STATE);
    for (int prop : {11, 16, 17}) {
        value.m_data = {bytes.data(), static_cast<int>(bytes.size())};
        CHECK(!change(unit, prop, &value, nullptr));
        auto applied = prop == 11 ? Header_GetImageList(ListView_GetHeader(window)) :
            ListView_GetImageList(window, prop == 16 ? LVSIL_SMALL : LVSIL_STATE);
        CHECK(applied && ImageList_GetImageCount(applied) == 1);
    }
    value = {};
    CHECK(!change(unit, 17, &value, nullptr));
    CHECK(ListView_GetImageList(window, LVSIL_STATE) == check_images);

    call(65, {integer(0)});
    call(66);
    CHECK(call(63).m_int == 0);
    CHECK(core(abi::NotifyLib::NasDetachCwndObject, unit, 0) == abi::NotifyPtr(window));
    CHECK(!core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    CHECK(core(abi::NotifyLib::NasAttachCwndObject, abi::NotifyPtr(window), unit));
    CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0) && !IsWindow(window));
    CHECK(!core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));

    int size = static_cast<int>(old.size());
    auto converted = snapshot(convert(old.data(), &size, upper, 0));
    CHECK(size == static_cast<int>(old.size()) + 20); // 版本 2/3 追加五个整型字段
    unit = make(converted.data(), size);
    CHECK(unit && take_text(call(48, {integer(0)})) == "SEED");
    CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
}
// 排序、双击编辑、导入导出、隔行变色四项新增能力的回归。
void exercise_features(abi::lib_info* lib, HWND parent) {
    using iext::list_view::Property;
    ShowWindow(parent, SW_SHOWNOACTIVATE);
    UpdateWindow(parent);
    auto& type = lib->m_pDataType[3];
    auto create = abi::GetInterface<abi::pfn_create_unit_t>(&type, abi::InterfaceId::CreateUnit);
    auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(&type, abi::InterfaceId::NotifyPropertyChanged);
    auto get = abi::GetInterface<abi::pfn_get_property_data_t>(&type, abi::InterfaceId::GetPropertyData);
    CHECK(create && change && get);
    const auto call = [&](int id, std::initializer_list<abi::mdata_inf> args = {}) {
        return invoke(lib->m_pCmdsFunc[id], args);
    };
    auto data = fixture();
    unit = create(data.data(), static_cast<int>(data.size()), WS_VISIBLE, parent, 123, nullptr, 0, 0, 320, 240,
        11, 22, nullptr, FALSE);
    CHECK(unit);
    const auto window = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    CHECK(IsWindow(window));
    const auto captions = [&](std::initializer_list<const char*> expected) {
        CHECK(ListView_GetItemCount(window) == static_cast<int>(expected.size()));
        int row = 0;
        for (const char* title : expected) {
            wchar_t text[64]{};
            ListView_GetItemText(window, row, 0, text, static_cast<int>(std::size(text)));
            CHECK(edk::os::from_wide(text) == title);
            ++row;
        }
    };
    call(66);
    for (const char* title : {"10", "2", "1"}) call(64, {{}, text(title)});
    captions({"10", "2", "1"});

    // 排序方法：纯数字按数值比较，并在表头显示箭头；混合符号/NaN 满足严格弱序。
    CHECK(call(90, {integer(0), integer(0)}).m_bool);
    captions({"1", "2", "10"});
    HDITEMW header{};
    header.mask = HDI_FORMAT;
    CHECK(Header_GetItem(ListView_GetHeader(window), 0, &header) && (header.fmt & HDF_SORTUP));
    CHECK(call(90, {integer(0), integer(1)}).m_bool);
    captions({"10", "2", "1"});
    CHECK(Header_GetItem(ListView_GetHeader(window), 0, &header) && (header.fmt & HDF_SORTDOWN));
    call(66);
    for (const char* title : {",", "0", "+1", "NaN", "10", "2"}) call(64, {{}, text(title)});
    CHECK(call(90, {integer(0), integer(0)}).m_bool);
    captions({"0", "+1", "2", "10", ",", "NaN"});
    CHECK(call(90, {integer(0), integer(1)}).m_bool);
    captions({"NaN", ",", "10", "2", "+1", "0"});

    // 点击表头排序：首次升序，再次同一列降序。
    abi::unit_property_value value{};
    value.m_bool = TRUE;
    CHECK(!change(unit, static_cast<int>(Property::SortOnClick), &value, nullptr));
    call(66);
    for (const char* title : {"3", "20", "1"}) call(64, {{}, text(title)});
    NMLISTVIEW click{};
    click.hdr = {window, 123, LVN_COLUMNCLICK};
    click.iSubItem = 0;
    SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&click));
    captions({"1", "3", "20"});
    SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&click));
    captions({"20", "3", "1"});

    // 隔行变色：第 1、3、5… 行用“隔行背景色”，第 2、4、6… 行用“隔行背景色二”。
    CHECK(!change(unit, static_cast<int>(Property::Alternate), &value, nullptr));
    value = {};
    value.m_clr = RGB(240, 244, 250);
    CHECK(!change(unit, static_cast<int>(Property::AlternateColor), &value, nullptr));
    value = {};
    value.m_clr = RGB(252, 248, 240);
    CHECK(!change(unit, static_cast<int>(Property::AlternateColor2), &value, nullptr));
    value = {};
    CHECK(get(unit, static_cast<int>(Property::AlternateColor), &value) && value.m_clr == RGB(240, 244, 250));
    CHECK(get(unit, static_cast<int>(Property::AlternateColor2), &value) && value.m_clr == RGB(252, 248, 240));
    NMLVCUSTOMDRAW draw{};
    draw.nmcd.hdr = {window, 123, NM_CUSTOMDRAW};
    draw.nmcd.dwDrawStage = CDDS_PREPAINT;
    CHECK(SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&draw)) == CDRF_NOTIFYITEMDRAW);
    draw.nmcd.dwDrawStage = CDDS_ITEMPREPAINT;
    draw.nmcd.dwItemSpec = 0;
    draw.clrTextBk = 0;
    CHECK(SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&draw)) == CDRF_NEWFONT);
    CHECK(draw.clrTextBk == RGB(240, 244, 250));
    draw.nmcd.dwItemSpec = 1;
    draw.clrTextBk = 0;
    CHECK(SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&draw)) == CDRF_NEWFONT);
    CHECK(draw.clrTextBk == RGB(252, 248, 240));
    draw.nmcd.dwItemSpec = 2;
    draw.nmcd.uItemState = CDIS_SELECTED; // 选中行保持系统高亮
    draw.clrTextBk = 0;
    CHECK(SendMessageW(parent, WM_NOTIFY, 123, reinterpret_cast<LPARAM>(&draw)) == CDRF_DODEFAULT);
    CHECK(draw.clrTextBk == 0);
    draw.nmcd.uItemState = 0;

    // 双击可编辑：关掉“允许编辑”后仍可编辑任意列，包括第 1 列。
    value = {};
    CHECK(!change(unit, static_cast<int>(Property::Editable), &value, nullptr));
    value.m_bool = TRUE;
    CHECK(!change(unit, static_cast<int>(Property::DoubleClickEdit), &value, nullptr));
    RECT row_rect{};
    CHECK(ListView_GetItemRect(window, 0, &row_rect, LVIR_BOUNDS));
    RECT cell{};
    cell.left = 1;
    CHECK(ListView_GetSubItemRect(window, 0, 1, LVIR_BOUNDS, &cell));
    allow_edit = true;
    SendMessageW(window, WM_LBUTTONDBLCLK, MK_LBUTTON,
        MAKELPARAM((cell.left + cell.right) / 2, (cell.top + cell.bottom) / 2));
    HWND editor = FindWindowExW(window, nullptr, L"EDIT", nullptr);
    CHECK(editor && IsWindowVisible(editor));
    SetWindowTextW(editor, L"改后");
    SendMessageW(editor, WM_KEYDOWN, VK_RETURN, 0);
    wchar_t caption[64]{};
    ListView_GetItemText(window, 0, 1, caption, static_cast<int>(std::size(caption)));
    CHECK(std::wstring_view(caption) == L"改后");
    CHECK(edited == edk::os::from_wide(L"改后"));

    RECT column_rect{};
    CHECK(Header_GetItemRect(ListView_GetHeader(window), 0, &column_rect));
    SendMessageW(window, WM_LBUTTONDBLCLK, MK_LBUTTON,
        MAKELPARAM((column_rect.left + column_rect.right) / 2, (row_rect.top + row_rect.bottom) / 2));
    editor = FindWindowExW(window, nullptr, L"EDIT", nullptr);
    CHECK(editor && IsWindowVisible(editor));
    SetWindowTextW(editor, L"首列");
    SendMessageW(editor, WM_KEYDOWN, VK_RETURN, 0);
    allow_edit = false;
    CHECK(!FindWindowExW(window, nullptr, L"EDIT", nullptr));
    ListView_GetItemText(window, 0, 0, caption, static_cast<int>(std::size(caption)));
    CHECK(std::wstring_view(caption) == L"首列");
    CHECK(edited == edk::os::from_wide(L"首列"));

    // 导出 / 导入：CSV 带表头，逗号自动加引号，导回后内容一致。
    call(53, {integer(0), integer(0), text("20")});
    call(53, {integer(0), integer(1), text("含,逗号")});
    wchar_t temp[MAX_PATH]{};
    CHECK(GetTempPathW(MAX_PATH, temp) > 0);
    const std::wstring csv = std::wstring(temp) + L"iext_lv_basic_test.csv";
    const auto path = edk::os::from_wide(csv);
    CHECK(call(91, {text(path.c_str()), integer(0), integer(1)}).m_bool);
    std::string bytes;
    if (std::FILE* file = _wfopen(csv.c_str(), L"rb")) {
        char buffer[512];
        size_t read{};
        while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) bytes.append(buffer, read);
        std::fclose(file);
    }
    CHECK(bytes.starts_with("First,Second\r\n20,\""));
    call(66);
    CHECK(call(92, {text(path.c_str()), integer(1)}).m_int == 3);
    captions({"20", "3", "1"});
    ListView_GetItemText(window, 0, 1, caption, static_cast<int>(std::size(caption)));
    CHECK(std::wstring_view(caption) == L"含,逗号");
    DeleteFileW(csv.c_str());

    // 无 BOM UTF-8 CSV 导入应正确按 UTF-8 解码，而非误按 GBK 乱码。
    const std::wstring utf8_csv = std::wstring(temp) + L"iext_lv_utf8_nobom.csv";
    const auto utf8_path = edk::os::from_wide(utf8_csv);
    const std::string utf8_raw = edk::os::from_wide(L"名称,值\r\n测试,42\r\n");
    if (std::FILE* file = _wfopen(utf8_csv.c_str(), L"wb")) {
        std::fwrite(utf8_raw.data(), 1, utf8_raw.size(), file);
        std::fclose(file);
    }
    call(66);
    CHECK(call(92, {text(utf8_path.c_str()), integer(1)}).m_int == 1);
    ListView_GetItemText(window, 0, 0, caption, static_cast<int>(std::size(caption)));
    CHECK(std::wstring_view(caption) == L"测试");
    ListView_GetItemText(window, 0, 1, caption, static_cast<int>(std::size(caption)));
    CHECK(std::wstring_view(caption) == L"42");
    DeleteFileW(utf8_csv.c_str());

    CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0) && !IsWindow(window));
    ShowWindow(parent, SW_HIDE);
}

std::vector<abi::byte_t> make_image_list(int cx, int cy, int count = 1) {
    IStream* stream{};
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)));
    auto images = ImageList_Create(cx, cy, ILC_COLOR32, count, 1);
    CHECK(images && ImageList_SetImageCount(images, count) && ImageList_Write(images, stream));
    ImageList_Destroy(images);
    STATSTG stat{};
    CHECK(SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)));
    std::vector<abi::byte_t> bytes{0x4d, 0x49, 0x54, 0x4c, 0xff, 0xff, 0xff, 0xff};
    bytes.resize(8 + stat.cbSize.LowPart);
    CHECK(SUCCEEDED(stream->Seek({}, STREAM_SEEK_SET, nullptr)));
    ULONG read{};
    CHECK(SUCCEEDED(stream->Read(bytes.data() + 8, stat.cbSize.LowPart, &read)) && read == stat.cbSize.LowPart);
    stream->Release();
    return bytes;
}

void exercise_image_list_scrollbar(abi::lib_info* lib, HWND parent) {
    using iext::list_view::Property;
    ShowWindow(parent, SW_SHOWNOACTIVATE);
    UpdateWindow(parent);
    auto& type = lib->m_pDataType[3];
    auto create = abi::GetInterface<abi::pfn_create_unit_t>(&type, abi::InterfaceId::CreateUnit);
    auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(&type, abi::InterfaceId::NotifyPropertyChanged);
    CHECK(create && change);
    const auto call = [&](int id, std::initializer_list<abi::mdata_inf> args = {}) {
        return invoke(lib->m_pCmdsFunc[id], args);
    };

    auto data = fixture(3, 0);
    unit = create(data.data(), static_cast<int>(data.size()), WS_VISIBLE, parent, 124, nullptr, 0, 0, 320, 400,
        11, 22, nullptr, FALSE);
    CHECK(unit);
    const auto window = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    CHECK(IsWindow(window) && IsWindowVisible(window));

    call(66);
    for (int i = 0; i < 17; ++i) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "row-%02d", i);
        CHECK(call(64, {{}, text(buf)}).m_int == i);
    }
    CHECK(ListView_GetItemCount(window) == 17);
    CHECK((GetWindowLongW(window, GWL_STYLE) & WS_VSCROLL) == 0);

    // 动态绑定 96x96 图片组后，行高撑大导致 17 行超出可视区域，应立即出现垂直滚动条。
    auto large1 = make_image_list(96, 96, 1);
    abi::unit_property_value value{};
    value.m_data = {large1.data(), static_cast<int>(large1.size())};
    CHECK(!change(unit, static_cast<int>(Property::Images), &value, nullptr));
    CHECK((GetWindowLongW(window, GWL_STYLE) & WS_VSCROLL) != 0);
    SCROLLINFO si{sizeof(si), SIF_ALL};
    CHECK(GetScrollInfo(window, SB_VERT, &si));
    CHECK(si.nPage > 0 && static_cast<int>(si.nPage) < si.nMax + 1);

    // 向下滚动后再替换为另一套 96x96 图片组，现有滚动位置应保持不变。
    CHECK(ListView_Scroll(window, 0, 300));
    si = {sizeof(si), SIF_ALL};
    CHECK(GetScrollInfo(window, SB_VERT, &si));
    CHECK(si.nPos > 0);
    const int scrolled_pos = si.nPos;

    auto large2 = make_image_list(96, 96, 2);
    value.m_data = {large2.data(), static_cast<int>(large2.size())};
    CHECK(!change(unit, static_cast<int>(Property::Images), &value, nullptr));
    CHECK((GetWindowLongW(window, GWL_STYLE) & WS_VSCROLL) != 0);
    si = {sizeof(si), SIF_ALL};
    CHECK(GetScrollInfo(window, SB_VERT, &si));
    CHECK(si.nPos == scrolled_pos);

    // 切回 16x16 图片组后 17 行重新完整可见，应立即隐藏垂直滚动条。
    auto small_images = make_image_list(16, 16, 1);
    value.m_data = {small_images.data(), static_cast<int>(small_images.size())};
    CHECK(!change(unit, static_cast<int>(Property::Images), &value, nullptr));
    CHECK((GetWindowLongW(window, GWL_STYLE) & WS_VSCROLL) == 0);

    CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0) && !IsWindow(window));
    ShowWindow(parent, SW_HIDE);
}

void exercise_units(abi::lib_info* lib, HWND parent, abi::lib_info* original) {
    const auto call = [&](int id, std::initializer_list<abi::mdata_inf> args = {}) {
        return invoke(lib->m_pCmdsFunc[id], args);
    };
    for (int typeIndex : {0, 1, 2, 4}) {
        auto& type = lib->m_pDataType[typeIndex];
        auto create = abi::GetInterface<abi::pfn_create_unit_t>(&type, abi::InterfaceId::CreateUnit);
        auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(&type, abi::InterfaceId::NotifyPropertyChanged);
        auto get = abi::GetInterface<abi::pfn_get_property_data_t>(&type, abi::InterfaceId::GetPropertyData);
        auto save = abi::GetInterface<abi::pfn_get_all_property_data_t>(&type, abi::InterfaceId::GetAllPropertyData);
        auto convert = abi::GetInterface<abi::pfn_lang_cnv_t>(&type, abi::InterfaceId::LangCnv);
        CHECK(create && change && get && save && convert);
        auto make = [&](abi::byte_t* bytes, int size) {
            return create(bytes,size,WS_VISIBLE,parent,101,nullptr,0,0,280,80,11,22,nullptr,0);
        };
        unit = make(nullptr,0);
        CHECK(unit);
        auto hwnd = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject,unit,0));
        CHECK(IsWindowUnicode(hwnd));
        abi::unit_property_value val{};
        if (typeIndex == 0) {
            val.m_bool=TRUE; change(unit,14,&val,nullptr);
            CHECK(call(16,{{},text("parent")}).m_int==0);
            CHECK(call(16,{integer(0),text("child")}).m_int==1);
            CHECK(call(1,{integer(0)}).m_int==1 && call(1,{integer(1)}).m_int==2);
            CHECK(call(83,{integer(1)}).m_int==0 && call(84,{integer(0)}).m_bool);
            CHECK(call(6,{integer(1),text("changed")}).m_bool);
            CHECK(call(7,{integer(1),integer(2)}).m_bool);
            CHECK(call(8,{integer(1),integer(3)}).m_bool);
            CHECK(call(9,{integer(1),integer(42)}).m_bool);
            CHECK(call(3,{integer(1)}).m_int==2 && call(4,{integer(1)}).m_int==3 && call(5,{integer(1)}).m_int==42);
            call(10,{integer(1)}); CHECK(call(87,{integer(1)}).m_bool);
            call(11,{integer(1)}); CHECK(!call(87,{integer(1)}).m_bool);
            call(12,{integer(0)}); CHECK(call(85,{integer(0)}).m_bool);
            call(13,{integer(0)}); CHECK(!call(85,{integer(0)}).m_bool);
            call(14,{integer(1)}); call(15,{integer(1)});
            call(89,{integer(-1),integer(2),integer(1)});
            CHECK(call(88,{integer(1)}).m_int==2);
            struct TextArray { int dims, count; const char* items[2]; } titles{1,2,{"A","B"}};
            abi::mdata_inf array{}; array.m_dtDataType=abi::sdt_text|abi::dt_is_ary; array.m_pAryData=&titles;
            CHECK(call(16,{{},array}).m_int==0 && call(0).m_int==4);
            CHECK(call(17,{integer(2)}).m_bool);
        } else if (typeIndex == 1) {
            CHECK(call(20,{text("one"),integer(80),text("tip"),{},integer(2)}).m_int==0);
            CHECK(call(20,{text("two"),integer(-1)}).m_int==1);
            CHECK(call(22).m_int==2 && call(25,{integer(0)}).m_int==80 && call(26,{integer(0)}).m_int==2);
            CHECK(take_text(call(24,{integer(0)}))=="tip");
            CHECK(call(30,{integer(0)}).m_int>0 && call(31,{integer(0)}).m_int>0);
            call(32,{integer(0),text("changed")}); call(33,{integer(0),text("tip2")});
            call(34,{integer(0),integer(100)}); call(35,{integer(0),integer(1)}); call(36,{integer(0),integer(7)});
            CHECK(call(27,{integer(0)}).m_int==7 && call(25,{integer(0)}).m_int==100);
            call(21,{integer(1)});
        } else if (typeIndex == 2) {
            CHECK(call(37,{{},integer(3),{},text("drop"),text("tip")}).m_int==0);
            CHECK(call(37,{{},integer(1)}).m_int==1);
            CHECK(call(39).m_int==2 && call(42,{integer(0)}).m_int==3);
            call(45,{integer(0),text("tip2")}); call(86,{integer(0),text("changed")});
            call(46,{integer(0),integer(4)}); CHECK((call(43,{integer(0)}).m_int&4)!=0);
            call(47,{integer(0),integer(4)}); CHECK((call(43,{integer(0)}).m_int&4)==0);
            CHECK(take_text(call(41,{integer(0)}))=="tip2" && call(44,{integer(0)}).m_int==-1);
            call(38,{integer(1)});
        } else {
            val.m_szText=const_cast<char*>("changed"); change(unit,0,&val,nullptr);
            CHECK(get(unit,0,&val) && std::string_view(val.m_szText)=="changed");
            HDC dc=CreateCompatibleDC(nullptr);
            HBITMAP bmp=CreateBitmap(280,80,1,1,nullptr);
            auto old=SelectObject(dc,bmp); PatBlt(dc,0,0,280,80,WHITENESS);
            SendMessageW(hwnd,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
            bool ink=false;
            for(int y=0;y<80 && !ink;++y) for(int x=0;x<280;++x) if(GetPixel(dc,x,y)==RGB(0,0,0)) { ink=true; break; }
            CHECK(ink);
            SelectObject(dc,old); DeleteObject(bmp); DeleteDC(dc);
        }
        auto bytes=snapshot(save(unit));
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject,unit,0) && !IsWindow(hwnd));
        int len=int(bytes.size());
        auto converted=snapshot(convert(bytes.data(),&len,upper,0));
        if (original) {
            auto legacy=abi::GetInterface<abi::pfn_lang_cnv_t>(&original->m_pDataType[typeIndex],abi::InterfaceId::LangCnv);
            if(legacy) {
                int legacySize=int(bytes.size());
                auto expected=snapshot(legacy(bytes.data(),&legacySize,upper,0));
                CHECK(legacySize==len && std::equal(expected.begin(),expected.begin()+len,converted.begin()));
            }
        }
        unit=make(converted.data(),len);
        CHECK(unit);
        if(typeIndex==0) {
            CHECK(take_text(call(2,{integer(1)}))=="CHANGED"); call(18); CHECK(call(0).m_int==0);
        } else if(typeIndex==1) {
            CHECK(take_text(call(23,{integer(0)}))=="CHANGED"); call(19); CHECK(call(22).m_int==0);
        } else if(typeIndex==2) CHECK(take_text(call(40,{integer(0)}))=="CHANGED");
        else CHECK(get(unit,0,&val) && std::string_view(val.m_szText)=="CHANGED");
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject,unit,0));
    }
}

void exercise_reparent(abi::lib_info* lib, HWND parent) {
    const auto call = [&](int id, std::initializer_list<abi::mdata_inf> args = {}) {
        return invoke(lib->m_pCmdsFunc[id], args);
    };
    const auto reset_events = [] { std::memset(events, 0, sizeof(events)); };
    HWND dock1 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 400, 300, parent, nullptr, nullptr, nullptr);
    HWND dock2 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 400, 300, parent, nullptr, nullptr, nullptr);
    CHECK(dock1 && dock2);

    // 1. ToolBar: create on parent, reparent -> dock1 (+ 0x806F), verify real click & dock1 WM_COMMAND fire ONCE each,
    //    stale parent WM_COMMAND does NOT fire, then reparent -> dock2, destroy dock1, verify still fires ONCE.
    {
        auto create = abi::GetInterface<abi::pfn_create_unit_t>(&lib->m_pDataType[2], abi::InterfaceId::CreateUnit);
        unit = create(nullptr, 0, WS_CLIPSIBLINGS, parent, 201, nullptr, 0, 0, 240, 32, 11, 22, nullptr, 0);
        CHECK(unit);
        auto tb = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
        CHECK(tb);
        CHECK(call(37, {{}, integer(0), {}, text("New"), text("tip")}).m_int == 0);
        SetParent(tb, dock1);
        SendMessageW(tb, 0x806F, 0, 0);
        ShowWindow(tb, SW_SHOWNA);
        reset_events();
        SendMessageW(tb, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
        SendMessageW(tb, WM_LBUTTONUP, 0, MAKELPARAM(5, 5));
        CHECK(events[0] == 1);
        SendMessageW(dock1, WM_COMMAND, 1, reinterpret_cast<LPARAM>(tb));
        CHECK(events[0] == 2);
        SendMessageW(parent, WM_COMMAND, 1, reinterpret_cast<LPARAM>(tb));
        CHECK(events[0] == 2);

        SetParent(tb, dock2);
        SendMessageW(tb, 0x806F, 0, 0);
        SendMessageW(dock1, WM_COMMAND, 1, reinterpret_cast<LPARAM>(tb));
        CHECK(events[0] == 2);
        SendMessageW(tb, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
        SendMessageW(tb, WM_LBUTTONUP, 0, MAKELPARAM(5, 5));
        CHECK(events[0] == 3);
        SendMessageW(dock2, WM_COMMAND, 1, reinterpret_cast<LPARAM>(tb));
        CHECK(events[0] == 4);
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
    }

    // 2. TreeBox: create on parent, reparent -> dock1 (+ 0x806F), verify BOTH real ComCtl32 WM_NOTIFY
    //    (sent to creation parent) AND direct container WM_NOTIFY (sent to dock1) fire ONCE each.
    {
        auto create = abi::GetInterface<abi::pfn_create_unit_t>(&lib->m_pDataType[0], abi::InterfaceId::CreateUnit);
        unit = create(nullptr, 0, WS_CLIPSIBLINGS, parent, 202, nullptr, 0, 0, 200, 120, 11, 22, nullptr, 0);
        CHECK(unit);
        auto tv = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
        CHECK(tv);
        CHECK(call(16, {{}, text("node1")}).m_int == 0);
        CHECK(call(16, {{}, text("node2")}).m_int == 1);
        SetParent(tv, dock1);
        SendMessageW(tv, 0x806F, 0, 0);
        ShowWindow(tv, SW_SHOWNA);
        reset_events();
        HTREEITEM root = TreeView_GetRoot(tv);
        HTREEITEM next = TreeView_GetNextSibling(tv, root);
        CHECK(root && next);
        TreeView_SelectItem(tv, next);
        CHECK(events[0] == 1);
        SendMessageW(tv, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(5, 5));
        CHECK(events[1] == 1);
        NMHDR nm{tv, 202, NM_DBLCLK};
        SendMessageW(dock1, WM_NOTIFY, 202, reinterpret_cast<LPARAM>(&nm));
        CHECK(events[1] == 2);

        SetParent(tv, dock2);
        SendMessageW(tv, 0x806F, 0, 0);
        SendMessageW(dock1, WM_NOTIFY, 202, reinterpret_cast<LPARAM>(&nm));
        CHECK(events[1] == 2);
        SendMessageW(dock2, WM_NOTIFY, 202, reinterpret_cast<LPARAM>(&nm));
        CHECK(events[1] == 3);
        TreeView_SelectItem(tv, root);
        CHECK(events[0] == 2);
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
    }

    // 3. ListView: create on parent, reparent -> dock1 (+ 0x806F), verify BOTH real ComCtl32 WM_NOTIFY
    //    AND direct container WM_NOTIFY fire ONCE each, plus repeated reparent -> dock2.
    {
        auto create = abi::GetInterface<abi::pfn_create_unit_t>(&lib->m_pDataType[3], abi::InterfaceId::CreateUnit);
        unit = create(nullptr, 0, WS_CLIPSIBLINGS, parent, 203, nullptr, 0, 0, 200, 120, 11, 22, nullptr, 0);
        CHECK(unit);
        auto lv = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
        CHECK(lv);
        CHECK(call(64, {{}, text("row0")}).m_int == 0);
        SetParent(lv, dock1);
        SendMessageW(lv, 0x806F, 0, 0);
        ShowWindow(lv, SW_SHOWNA);
        reset_events();
        LVITEMW focus{};
        focus.stateMask = LVIS_FOCUSED;
        focus.state = LVIS_FOCUSED;
        SendMessageW(lv, LVM_SETITEMSTATE, 0, reinterpret_cast<LPARAM>(&focus));
        CHECK(events[0] == 1);
        NMHDR click{lv, 203, NM_CLICK};
        SendMessageW(dock1, WM_NOTIFY, 203, reinterpret_cast<LPARAM>(&click));
        CHECK(events[4] == 1);

        SetParent(lv, dock2);
        SendMessageW(lv, 0x806F, 0, 0);
        SendMessageW(dock1, WM_NOTIFY, 203, reinterpret_cast<LPARAM>(&click));
        CHECK(events[4] == 1);
        SendMessageW(dock2, WM_NOTIFY, 203, reinterpret_cast<LPARAM>(&click));
        CHECK(events[4] == 2);
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
    }

    // 4. StatusBar: reparent -> dock2, destroy dock1 first, verify WM_SIZE on dock2 works cleanly.
    {
        auto create = abi::GetInterface<abi::pfn_create_unit_t>(&lib->m_pDataType[1], abi::InterfaceId::CreateUnit);
        unit = create(nullptr, 0, WS_CLIPSIBLINGS, parent, 204, nullptr, 0, 0, 200, 24, 11, 22, nullptr, 0);
        CHECK(unit);
        auto sb = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
        CHECK(sb);
        SetParent(sb, dock1);
        SendMessageW(sb, 0x806F, 0, 0);
        SetParent(sb, dock2);
        SendMessageW(sb, 0x806F, 0, 0);
        DestroyWindow(dock1);
        SendMessageW(dock2, WM_SIZE, SIZE_RESTORED, MAKELPARAM(360, 240));
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
    }

    DestroyWindow(dock2);
}

void exercise_bulk(abi::lib_info* lib, HWND parent, bool static_entry) {
    using iext::list_view::Property;
    using Clock = std::chrono::steady_clock;
    constexpr int insert = 64, rows = 10000, child_id = 123;
    auto type = lib->m_pDataType[3];
    if (static_entry) type.m_pfnGetInterface = &iext_GetInterface_ListView;
    const auto create = abi::GetInterface<abi::pfn_create_unit_t>(&type, abi::InterfaceId::CreateUnit);
    const auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(&type, abi::InterfaceId::NotifyPropertyChanged);
    const auto save = abi::GetInterface<abi::pfn_get_all_property_data_t>(&type, abi::InterfaceId::GetAllPropertyData);
    const auto command = static_entry ? &iext_fnLVInsert : lib->m_pCmdsFunc[insert];
    auto original = fixture();
    unit = create(original.data(), static_cast<int>(original.size()), WS_VISIBLE, parent,
                  child_id, nullptr, 0, 0, 320, 180, 11, 22, nullptr, FALSE);
    CHECK(unit);
    const auto window = reinterpret_cast<HWND>(core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    CHECK(IsWindow(window) && IsWindowVisible(window));
    CHECK((GetWindowLongW(window, GWL_STYLE) & (LVS_TYPEMASK | LVS_OWNERDATA)) == LVS_REPORT);

    edk::bytes items;
    edk::archive_writer out(items);
    for (int i = 0; i < rows; ++i) {
        out << std::uint8_t{0} << -1 << -1 << 0 << i;
        constexpr char caption[] = "batch row";
        out.write_raw({reinterpret_cast<const abi::byte_t*>(caption), sizeof(caption)});
        constexpr char tip[] = "last row tip";
        if (i == rows - 1)
            out.write_raw({reinterpret_cast<const abi::byte_t*>(tip), sizeof(tip)});
        else
            out << std::uint8_t{0};
    }
    abi::unit_property_value data{};
    data.m_data = {&items[0], static_cast<int>(items.size())};
    const auto verify_tip = [&](int row) {
        wchar_t text[32]{};
        NMLVGETINFOTIPW tip{};
        tip.hdr = {window, child_id, LVN_GETINFOTIPW};
        tip.iItem = row;
        tip.pszText = text;
        tip.cchTextMax = static_cast<int>(std::size(text));
        SendMessageW(parent, WM_NOTIFY, child_id, reinterpret_cast<LPARAM>(&tip));
        CHECK(std::wstring_view(text) == L"last row tip");
    };
    const auto millis = [](Clock::duration elapsed) {
        return std::chrono::duration<double, std::milli>(elapsed).count();
    };
    const int trials = static_entry ? 1 : 3;
    for (int trial = 0; trial < trials; ++trial) {
        UpdateWindow(window);
        const auto start = Clock::now();
        CHECK(!change(unit, static_cast<int>(Property::Items), &data, nullptr));
        const double bulk = millis(Clock::now() - start);
        CHECK(ListView_GetItemCount(window) == rows);
        LVITEMW last{.mask = LVIF_PARAM, .iItem = rows - 1};
        CHECK(ListView_GetItem(window, &last) && last.lParam == rows - 1);
        verify_tip(rows - 1);
        const auto saved = snapshot(save(unit));
        CHECK(std::search(saved.begin(), saved.end(), items.begin(), items.end()) != saved.end());
        CHECK(invoke(command, {integer(0), text("head")}).m_int == 0);
        verify_tip(rows);
        CHECK(ListView_DeleteItem(window, 0));
        verify_tip(rows - 1);
        CHECK(IsWindowVisible(window));
        CHECK(invoke(command, {integer(INT_MAX), text("tail")}).m_int == rows);
        CHECK(ListView_DeleteAllItems(window));
        const auto append = [&](bool pause_redraw) {
            abi::mdata_inf args[] = {{}, {}, text("batch row")};
            args[0].m_unit = {11, 22};
            if (pause_redraw) SendMessageW(window, WM_SETREDRAW, FALSE, 0);
            const auto begin = Clock::now();
            for (int i = 0; i < rows; ++i) {
                abi::mdata_inf result{};
                command(&result, static_cast<int>(std::size(args)), args);
                CHECK(result.m_int == i);
            }
            const auto ms = millis(Clock::now() - begin);
            if (pause_redraw) SendMessageW(window, WM_SETREDRAW, TRUE, 0);
            CHECK(ListView_GetItemCount(window) == rows);
            CHECK(ListView_DeleteAllItems(window));
            return ms;
        };
        const double normal = append(false);
        const double paused = append(true);
        std::printf("trial %d (%s, %d rows): replace=%.2f ms append=%.2f ms append_paused=%.2f ms\n",
                    trial + 1, static_entry ? "static" : "FNE", rows, bulk, normal, paused);
        std::fflush(stdout);
    }
    ShowWindow(window, SW_HIDE);
    CHECK(!change(unit, static_cast<int>(Property::Items), &data, nullptr));
    CHECK(!IsWindowVisible(window) && ListView_GetItemCount(window) == rows);
    CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));

    struct InsertOrder {
        int view, sort;
        int explicit_index, omitted_index, negative_index;
    };
    constexpr InsertOrder orders[] = {
        {0, 0, 1, 2, 3}, // 大图标和小图标视图均从尾部插入
        {1, 0, 1, 2, 3},
        {2, 0, 0, 2, 3}, // 列表和报表视图接受指定位置
        {3, 0, 0, 2, 3},
        {3, 1, 1, 0, 3}, // 自动排序由原生控件返回实际索引
        {3, 2, 0, 2, 0},
    };
    for (const auto& order : orders) {
        auto style_data = fixture(order.view, order.sort);
        unit = create(style_data.data(), static_cast<int>(style_data.size()), 0, parent,
                      child_id, nullptr, 0, 0, 320, 180, 11, 22, nullptr, FALSE);
        CHECK(unit);
        CHECK(invoke(command, {integer(0), text("z-last")}).m_int == order.explicit_index);
        CHECK(invoke(command, {{}, text("a-first")}).m_int == order.omitted_index);
        CHECK(invoke(command, {integer(-1), text("zz-end")}).m_int == order.negative_index);
        CHECK(core(abi::NotifyLib::NasDeleteCwndObject, unit, 0));
    }
    std::puts("PASS: bulk inserts, row indexes and values, tooltip shifts, archive bytes, hiding, icon view and native sorting");
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3 || argc > 4) { std::fputs("Usage: list_view_basic_test iext.fne krnln.fne [original-iext.fne | --bulk | --bulk-static]\n", stderr); return 2; }
    auto lib = open_library(argv[1]);
    core = open_library(argv[2])->m_pfnNotify;
    const auto host_ptr = reinterpret_cast<UINT_PTR>(&host);
    core(abi::NotifyLib::SysNotifyFunction, host_ptr, 0);
    lib->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, host_ptr, 0);
    HWND parent = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr, nullptr, nullptr);
    CHECK(parent);
    const std::wstring_view mode = argc == 4 ? argv[3] : L"";
    if (mode == L"--bulk" || mode == L"--bulk-static") {
        iext_ProcessNotifyLib(abi::NotifyLib::SysNotifyFunction, host_ptr, 0);
        ShowWindow(parent, SW_SHOWNOACTIVATE);
        exercise_bulk(lib, parent, mode == L"--bulk-static");
        DestroyWindow(parent);
        return 0;
    }
    auto original = argc == 4 ? open_library(argv[3]) : nullptr;
    CHECK(original != lib);
    exercise(lib, parent, original);
    exercise_features(lib, parent);
    exercise_image_list_scrollbar(lib, parent);
    exercise_units(lib, parent, original);
    exercise_reparent(lib, parent);
    iext_ProcessNotifyLib(abi::NotifyLib::SysNotifyFunction, host_ptr, 0);
    auto create = reinterpret_cast<abi::pfn_create_unit_t>(iext_GetInterface_ListView(abi::InterfaceId::CreateUnit));
    CHECK(create);
    unit = create(nullptr, 0, 0, parent, 1, nullptr, 0, 0, 100, 50, 11, 22, nullptr, 0);
    CHECK(unit);
    CHECK(invoke(iext_fnLVInsert, {{}, text("static")}).m_int == 0);
    CHECK(invoke(iext_fnLVGetCount, {}).m_int == 1);
    DestroyWindow(parent);
    CHECK(!core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    std::printf("PASS (ACP %u): 5 controls, tree/status/toolbar commands, label paint, 9 ListView events, font, image lists, archive%s, Rust HUNIT and static consumer\n",
                GetACP(), original ? " with original iext" : "");
}
