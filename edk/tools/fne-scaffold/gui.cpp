#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include "easyc/util/text.hpp"
#include "launcher.hpp"

#include <chrono>
#include <exception>
#include <filesystem>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#pragma comment(linker, "/manifestdependency:\"type='win32' " \
                        "name='Microsoft.Windows.Common-Controls' version='6.0.0.0' " \
                        "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

namespace fs = std::filesystem;
using namespace fne_scaffold;

constexpr wchar_t WindowClass[] = L"FneScaffold";
constexpr wchar_t WindowTitle[] = L"支持库工程生成器";
constexpr int ClientWidth = 680;
constexpr int ClientHeight = 410;
constexpr UINT_PTR GenerationTimer = 1;
constexpr int VisualStudioOption = 0;
constexpr int CMakeOption = 1;
constexpr int RustOption = 2;

enum ControlId {
    SelectSource = 100,
    OutputDirectory,
    SelectDirectory,
    Generate,
    OpenSolution,
    OpenFolder,
};

struct ReleaseCom {
    void operator()(IUnknown* object) const { object->Release(); }
};

fs::path PackageDirectory() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size()) {
        throw std::runtime_error("无法定位生成工具。");
    }
    path.resize(length);
    return fs::path(path).parent_path();
}

fs::path ChoosePath(HWND owner, bool selectFolder) {
    IFileOpenDialog* instance = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&instance)))) {
        throw std::runtime_error("无法打开系统选择窗口。");
    }
    std::unique_ptr<IFileOpenDialog, ReleaseCom> dialog(instance);
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
    options |= selectFolder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST;
    dialog->SetOptions(options);
    if (selectFolder) {
        dialog->SetTitle(L"选择输出目录");
    } else {
        dialog->SetTitle(L"选择支持库");
        const COMDLG_FILTERSPEC filter{L"易语言支持库 (*.fne)", L"*.fne"};
        dialog->SetFileTypes(1, &filter);
    }

    const HRESULT shown = dialog->Show(owner);
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        return {};
    }
    IShellItem* selection = nullptr;
    if (FAILED(shown) || FAILED(dialog->GetResult(&selection))) {
        throw std::runtime_error("无法读取选中的路径。");
    }
    std::unique_ptr<IShellItem, ReleaseCom> item(selection);
    PWSTR rawPath = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath))) {
        throw std::runtime_error("选中的位置没有本地路径。");
    }
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(rawPath, &CoTaskMemFree);
    return fs::path(path.get());
}

std::wstring ReadText(HWND control) {
    std::wstring text(GetWindowTextLengthW(control) + 1, L'\0');
    const int length = GetWindowTextW(control, text.data(), static_cast<int>(text.size()));
    text.resize(length);
    return text;
}

class Window {
public:
    explicit Window(fs::path package) : package_(std::move(package)) {
        HDC screen = GetDC(nullptr);
        dpi_ = GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(nullptr, screen);
    }

    ~Window() {
        DeleteObject(font_);
        DeleteObject(titleFont_);
    }

    int Run(HINSTANCE instance, int show, const fs::path& initialSource) {
        const WNDCLASSW registration{
            .lpfnWndProc = Dispatch,
            .hInstance = instance,
            .hIcon = LoadIconW(nullptr, IDI_APPLICATION),
            .hCursor = LoadCursorW(nullptr, IDC_ARROW),
            .hbrBackground = GetSysColorBrush(COLOR_BTNFACE),
            .lpszClassName = WindowClass,
        };
        if (!RegisterClassW(&registration)) {
            throw std::runtime_error("无法注册窗口。");
        }
        constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT bounds{0, 0, Scale(ClientWidth), Scale(ClientHeight)};
        AdjustWindowRectEx(&bounds, style, FALSE, 0);
        if (!CreateWindowExW(0, WindowClass, WindowTitle, style, CW_USEDEFAULT, CW_USEDEFAULT,
                            bounds.right - bounds.left, bounds.bottom - bounds.top, nullptr,
                            nullptr, instance, this)) {
            throw std::runtime_error("无法创建窗口。");
        }
        ShowWindow(hwnd_, show);
        if (!initialSource.empty()) {
            try {
                SetSource(initialSource);
            } catch (const std::exception& error) {
                ShowError(error.what());
            }
        }
        SetFocus(selectSource_);

        MSG message{};
        BOOL received = 0;
        while ((received = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            if (!IsDialogMessageW(hwnd_, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        return received == -1 ? 1 : static_cast<int>(message.wParam);
    }

private:
    static LRESULT CALLBACK Dispatch(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            window = static_cast<Window*>(create->lpCreateParams);
            window->hwnd_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        }
        if (window) {
            try {
                return window->HandleMessage(message, wParam, lParam);
            } catch (const std::exception& error) {
                window->ShowError(error.what());
                return message == WM_CREATE ? -1 : 0;
            }
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    int Scale(int value) const { return MulDiv(value, dpi_, USER_DEFAULT_SCREEN_DPI); }

    HWND Control(const wchar_t* type, const wchar_t* caption, DWORD style,
                 int x, int y, int width, int height, int id = 0, DWORD exStyle = 0) {
        const HWND control = CreateWindowExW(
            exStyle, type, caption, WS_CHILD | WS_VISIBLE | style,
            Scale(x), Scale(y), Scale(width), Scale(height),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        if (!control) {
            throw std::runtime_error("无法创建窗口控件。");
        }
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
        return control;
    }

    void CreateControls() {
        font_ = CreateFontW(-Scale(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, 0, 0, 0, 0, L"Microsoft YaHei UI");
        titleFont_ = CreateFontW(-Scale(25), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, 0, 0, 0, 0, L"Microsoft YaHei UI");
        const HWND title = Control(L"STATIC", WindowTitle, 0, 24, 20, 632, 34);
        SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(titleFont_), FALSE);

        const DWORD button = WS_TABSTOP | BS_PUSHBUTTON;
        const DWORD readOnly = ES_READONLY | ES_AUTOHSCROLL;
        selectSource_ = Control(L"BUTTON", L"拖入 .fne 文件，或点击选择", button,
                                24, 68, 632, 50, SelectSource);
        sourceText_ = Control(L"EDIT", L"", readOnly, 24, 128, 516, 27, 0, WS_EX_CLIENTEDGE);
        archText_ = Control(L"STATIC", L"等待识别", SS_CENTER | SS_CENTERIMAGE,
                            552, 128, 104, 27);

        Control(L"STATIC", L"输出目录", 0, 24, 172, 130, 22);
        outputDirectory_ = Control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                                   24, 198, 516, 28, OutputDirectory, WS_EX_CLIENTEDGE);
        selectDirectory_ = Control(L"BUTTON", L"浏览…", button,
                                    552, 198, 104, 28, SelectDirectory);
        Control(L"STATIC", L"工程路径", 0, 24, 240, 74, 22);
        projectPath_ = Control(L"EDIT", L"", readOnly, 104, 237, 552, 27, 0, WS_EX_CLIENTEDGE);

        Control(L"STATIC", L"工程格式", 0, 24, 281, 74, 22);
        format_ = Control(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP,
                          104, 277, 213, 140);
        SendMessageW(format_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"VS2026 解决方案"));
        SendMessageW(format_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"CMake 工程"));
        SendMessageW(format_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Rust 工程 (edk-rs)"));
        SendMessageW(format_, CB_SETCURSEL, VisualStudioOption, 0);
        generate_ = Control(L"BUTTON", L"生成工程", WS_TABSTOP | BS_DEFPUSHBUTTON,
                            540, 273, 116, 34, Generate);

        status_ = Control(L"EDIT", L"选择 .fne 后即可生成工程。", ES_MULTILINE | ES_READONLY |
                          ES_AUTOVSCROLL | WS_VSCROLL, 24, 322, 632, 35, 0);
        openSolution_ = Control(L"BUTTON", L"打开解决方案", button,
                                408, 366, 120, 30, OpenSolution);
        openFolder_ = Control(L"BUTTON", L"打开输出目录", button,
                              536, 366, 120, 30, OpenFolder);

        PushControlState();
    }

    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_CREATE:
            CreateControls();
            return 0;
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED) {
                switch (LOWORD(wParam)) {
                case SelectSource: {
                    const fs::path file = ChoosePath(hwnd_, false);
                    if (!file.empty()) {
                        SetSource(file);
                    }
                    return 0;
                }
                case SelectDirectory: {
                    const fs::path folder = ChoosePath(hwnd_, true);
                    if (!folder.empty()) {
                        SetWindowTextW(outputDirectory_, folder.c_str());
                    }
                    return 0;
                }
                case Generate:
                    StartGeneration();
                    return 0;
                case OpenSolution:
                    OpenPath(result_.solution);
                    return 0;
                case OpenFolder:
                    OpenPath(result_.project);
                    return 0;
                }
            }
            if (LOWORD(wParam) == OutputDirectory && HIWORD(wParam) == EN_CHANGE) {
                UpdateProjectPath();
                return 0;
            }
            break;
        case WM_DROPFILES:
            DropSource(reinterpret_cast<HDROP>(wParam));
            return 0;
        case WM_TIMER:
            if (wParam == GenerationTimer) {
                FinishGeneration();
                return 0;
            }
            break;
        case DM_GETDEFID:
            return IsWindowEnabled(generate_) ? MAKELRESULT(Generate, DC_HASDEFID) : 0;
        case WM_CLOSE:
            if (worker_.valid()) {
                FinishGeneration();
                if (worker_.valid()) {
                    SetStatus(L"正在生成工程，完成后即可关闭窗口。");
                    return 0;
                }
            }
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd_, message, wParam, lParam);
    }

    void DropSource(HDROP drop) {
        struct FinishDrop {
            HDROP handle;
            ~FinishDrop() { DragFinish(handle); }
        } cleanup{drop};
        if (worker_.valid()) {
            return;
        }
        if (DragQueryFileW(drop, 0xffffffff, nullptr, 0) != 1) {
            throw std::runtime_error("请一次拖入一个 .fne 文件。");
        }
        const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
        std::wstring file(length + 1, L'\0');
        DragQueryFileW(drop, 0, file.data(), length + 1);
        file.resize(length);
        SetSource(file);
    }

    void SetSource(const fs::path& file) {
        if (CompareStringOrdinal(file.extension().c_str(), -1, L".fne", -1, TRUE) != CSTR_EQUAL) {
            throw std::runtime_error("请选择扩展名为 .fne 的支持库。");
        }
        std::error_code error;
        const fs::path source = fs::absolute(file, error).lexically_normal();
        if (error || !fs::is_regular_file(source, error)) {
            throw std::runtime_error("找不到选中的 .fne 文件。");
        }
        const FneMachine machine = ReadFneMachine(source);
        source_ = source;
        SetWindowTextW(sourceText_, source_.c_str());
        SetWindowTextW(archText_, machine == FneMachine::X86 ? L"x86 · 32 位" : L"x64 · 64 位");
        if (ReadText(outputDirectory_).empty()) {
            SetWindowTextW(outputDirectory_, source_.parent_path().c_str());
        }
        SetStatus(L"已识别支持库。请选择输出目录和工程格式。");
        UpdateProjectPath();
    }

    void UpdateProjectPath() {
        const fs::path parent = ReadText(outputDirectory_);
        destination_.clear();
        if (!parent.empty() && !source_.empty()) {
            std::error_code error;
            const fs::path absolute = fs::absolute(parent / source_.stem(), error);
            if (!error) {
                destination_ = absolute.lexically_normal();
            }
        }
        SetWindowTextW(projectPath_, destination_.c_str());
        PushControlState();
    }

    void PushControlState() {
        const bool idle = !worker_.valid();
        DragAcceptFiles(hwnd_, idle);
        EnableWindow(selectSource_, idle);
        EnableWindow(outputDirectory_, idle);
        EnableWindow(selectDirectory_, idle);
        EnableWindow(format_, idle);
        EnableWindow(generate_, idle && !destination_.empty() && destination_ != result_.project);
        EnableWindow(openSolution_, idle && !result_.solution.empty());
        EnableWindow(openFolder_, idle && !result_.project.empty());
    }

    void StartGeneration() {
        if (worker_.valid() || destination_.empty() || destination_ == result_.project) {
            return;
        }
        std::error_code error;
        if (!fs::is_directory(destination_.parent_path(), error)) {
            throw std::runtime_error("请先选择已有的输出目录。");
        }
        if (fs::exists(destination_, error)) {
            throw std::runtime_error("工程目录已存在。请选择其他输出目录。");
        }
        const auto selected = SendMessageW(format_, CB_GETCURSEL, 0, 0);
        const ProjectFormat format = selected == VisualStudioOption ? ProjectFormat::VisualStudio
            : selected == RustOption ? ProjectFormat::Rust
            : ProjectFormat::CMake;
        if (!SetTimer(hwnd_, GenerationTimer, 80, nullptr)) {
            throw std::runtime_error("无法启动生成任务。");
        }
        try {
            worker_ = std::async(std::launch::async, GenerateProject, source_, destination_,
                                 format, package_);
        } catch (...) {
            KillTimer(hwnd_, GenerationTimer);
            throw;
        }
        result_ = {};
        SetStatus(L"正在读取支持库并生成工程…");
        PushControlState();
    }

    void FinishGeneration() {
        using namespace std::chrono_literals;
        if (!worker_.valid() || worker_.wait_for(0ms) != std::future_status::ready) {
            return;
        }
        KillTimer(hwnd_, GenerationTimer);
        try {
            result_ = worker_.get();
            if (result_.warning.empty()) {
                SetStatus(L"工程生成完成。");
            } else {
                const std::wstring warning = easyc::text::Utf8ToWide(result_.warning);
                SetStatus(L"已生成 CMake 工程。Visual Studio 解决方案生成失败。");
                MessageBoxW(hwnd_, warning.c_str(), WindowTitle, MB_OK | MB_ICONWARNING);
            }
        } catch (const std::exception& error) {
            ShowError(error.what());
        }
        PushControlState();
    }

    void SetStatus(const wchar_t* status) { SetWindowTextW(status_, status); }

    void ShowError(const char* error) {
        const std::wstring message = easyc::text::Utf8ToWide(error);
        SetStatus(message.c_str());
        MessageBoxW(hwnd_, message.c_str(), WindowTitle, MB_OK | MB_ICONERROR);
    }

    void OpenPath(const fs::path& path) {
        if (!path.empty() &&
            reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr,
                                                     nullptr, SW_SHOWNORMAL)) <= 32) {
            throw std::runtime_error("无法打开选中的路径。");
        }
    }

    fs::path package_;
    fs::path source_;
    fs::path destination_;
    GenerationResult result_;
    std::future<GenerationResult> worker_;
    int dpi_ = USER_DEFAULT_SCREEN_DPI;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT titleFont_ = nullptr;
    HWND selectSource_ = nullptr;
    HWND sourceText_ = nullptr;
    HWND archText_ = nullptr;
    HWND outputDirectory_ = nullptr;
    HWND selectDirectory_ = nullptr;
    HWND projectPath_ = nullptr;
    HWND format_ = nullptr;
    HWND generate_ = nullptr;
    HWND status_ = nullptr;
    HWND openSolution_ = nullptr;
    HWND openFolder_ = nullptr;
};

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        MessageBoxW(nullptr, L"无法初始化系统文件选择器。", WindowTitle, MB_OK | MB_ICONERROR);
        return 1;
    }
    int result = 1;
    try {
        int argumentCount = 0;
        const std::unique_ptr<wchar_t*, decltype(&LocalFree)> arguments(
            CommandLineToArgvW(GetCommandLineW(), &argumentCount), &LocalFree);
        const fs::path initialSource = arguments && argumentCount == 2
            ? fs::path(arguments.get()[1]) : fs::path{};
        Window window(PackageDirectory());
        result = window.Run(instance, show, initialSource);
    } catch (const std::exception& error) {
        MessageBoxW(nullptr, easyc::text::Utf8ToWide(error.what()).c_str(),
                    WindowTitle, MB_OK | MB_ICONERROR);
    }
    CoUninitialize();
    return result;
}
