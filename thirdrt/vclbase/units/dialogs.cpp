#include "controls.hpp"
#include "properties.hpp"
#include <dlgs.h>

namespace vclbase {
namespace prop = property;
namespace {

UINT find_message() {
    static const auto message = RegisterWindowMessageW(FINDMSGSTRINGW);
    return message;
}

std::wstring make_filter(const std::wstring& text) {
    if (text.empty()) return std::wstring(L"所有文件\0*.*\0", 10);
    auto result=text;
    for (auto& ch : result)
        if (ch==L'|') ch=L'\0';
    if (result.back()!=L'\0') result.push_back(L'\0');
    return result;
}

} // namespace

bool ColorDialog::open() {
    CHOOSECOLORW data{};
    data.lStructSize=sizeof(data);
    data.hwndOwner=owner;
    data.rgbResult=property_color(num(prop::ColorDialog::Color));
    data.lpCustColors=customColors.data();
    data.Flags=CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&data)) return false;
    num(prop::ColorDialog::Color)=data.rgbResult;
    return true;
}

FindDialog::~FindDialog() {
    close();
    if (owner) RemoveWindowSubclass(owner,route,reinterpret_cast<UINT_PTR>(this));
}

bool FindDialog::open() {
    using namespace prop::FindDialog;
    if (dialog && IsWindow(dialog)) {
        SetForegroundWindow(dialog);
        return true;
    }
    const auto value=edk::os::to_wide(str(SearchText));
    wcsncpy_s(buffer.data(),buffer.size(),value.c_str(),_TRUNCATE);
    request={};
    request.lStructSize=sizeof(request);
    request.hwndOwner=owner;
    request.lpstrFindWhat=buffer.data();
    request.wFindWhatLen=static_cast<WORD>(buffer.size());
    request.Flags=(num(Down)?FR_DOWN:0) | (num(WholeWord)?FR_WHOLEWORD:0) | (num(MatchCase)?FR_MATCHCASE:0) |
        (num(DisableUpDown)?FR_NOUPDOWN:0) | (num(DisableWholeWord)?FR_NOWHOLEWORD:0) |
        (num(DisableMatchCase)?FR_NOMATCHCASE:0) | (num(HideUpDown)?FR_HIDEUPDOWN:0) |
        (num(HideWholeWord)?FR_HIDEWHOLEWORD:0) | (num(HideMatchCase)?FR_HIDEMATCHCASE:0);
    if (!SetWindowSubclass(owner,route,reinterpret_cast<UINT_PTR>(this),reinterpret_cast<DWORD_PTR>(this)))
        return false;
    dialog=FindTextW(&request);
    if (!dialog) {
        RemoveWindowSubclass(owner,route,reinterpret_cast<UINT_PTR>(this));
        return false;
    }
    fire(1);
    return true;
}

void FindDialog::close() {
    if (dialog && IsWindow(dialog)) SendMessageW(dialog,WM_CLOSE,0,0);
    dialog=nullptr;
}

void FindDialog::apply(int property) {
    Control::apply(property);
    using namespace prop::FindDialog;
    if (property==SearchText && dialog) SetDlgItemTextW(dialog,edt1,edk::os::to_wide(str(SearchText)).c_str());
    if (property==FindNext && num(FindNext)) {
        num(FindNext)=0;
        if (dialog) SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDOK,BN_CLICKED),
                                 reinterpret_cast<LPARAM>(GetDlgItem(dialog,IDOK)));
    }
}

LRESULT CALLBACK FindDialog::route(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto* self=reinterpret_cast<FindDialog*>(data);
    if (msg==WM_NCDESTROY) {
        self->owner=nullptr;
        RemoveWindowSubclass(hwnd,route,key);
    } else if (msg==find_message() && lp==reinterpret_cast<LPARAM>(&self->request)) {
        if (auto state=find(self->window)) self->notify(*reinterpret_cast<FINDREPLACEW*>(lp));
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}

void FindDialog::notify(const FINDREPLACEW& state) {
    using namespace prop::FindDialog;
    str(SearchText)=edk::os::from_wide(buffer.data());
    num(Down)=(state.Flags&FR_DOWN)!=0;
    num(WholeWord)=(state.Flags&FR_WHOLEWORD)!=0;
    num(MatchCase)=(state.Flags&FR_MATCHCASE)!=0;
    if (state.Flags&FR_DIALOGTERM) { dialog=nullptr; fire(2); }
    else if (state.Flags&FR_FINDNEXT) fire(0);
}

bool PictureDialog::open() {
    using namespace prop::PictureDialog;
    std::array<wchar_t,32768> filename{};
    auto path=edk::os::to_wide(str(FileName));
    wcsncpy_s(filename.data(),filename.size(),path.c_str(),_TRUNCATE);
    const auto filter=make_filter(edk::os::to_wide(str(Filter)));
    const auto initial=edk::os::to_wide(str(InitalDir));
    const auto ext=edk::os::to_wide(str(DefaultExt));
    OPENFILENAMEW data{};
    data.lStructSize=sizeof(data);
    data.hwndOwner=owner;
    data.lpstrFilter=filter.c_str();
    data.nFilterIndex=std::max(num(FilterIndex),1);
    data.lpstrFile=filename.data();
    data.nMaxFile=static_cast<DWORD>(filename.size());
    data.lpstrInitialDir=initial.empty()?nullptr:initial.c_str();
    data.lpstrDefExt=ext.empty()?nullptr:ext.c_str();
    data.Flags=OFN_EXPLORER | OFN_NOCHANGEDIR | (num(CrteatePrompt)?OFN_CREATEPROMPT:0) |
        (num(FileMustExist)?OFN_FILEMUSTEXIST:0) | (num(PathMustExist)?OFN_PATHMUSTEXIST:0);
    if (!GetOpenFileNameW(&data)) return false;
    num(FilterIndex)=static_cast<int>(data.nFilterIndex);
    str(FileName)=edk::os::from_wide(filename.data());
    return true;
}

} // namespace vclbase


