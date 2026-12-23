#pragma once
#include <edk.hpp>
#include <windows.h>
#include <commctrl.h>
namespace abi = edk::abi;

namespace workspace {
enum class Kind { Client, Document, Dock, Pane };
enum Op {
    Create,
    Current,
    Cascade,
    Horizontal,
    Vertical,
    Icons,
    Next,
    Previous,
    Close,
    Activate,
    FindControl,
    Size,
    Float,
    Dock,
    Arrange,
    FloatMenu,
    DockMenu,
    RefreshMenu,
    DockBeside,
    IsFloating,
    DockSide,
    DynBindWindow,
    DynUnbind,
    DynFloat,
    DynDock,
    DynRefresh,
    DynIsFloating,
    DynDockSide,
    CreateFromTemplate,
    DocumentCount,
    SetTabColor,
    CombineWith,
    Uncombine,
    SaveLayout,
    LoadLayout,
    AttachStatusBar,
    PaneClientSize,
    SetClassicTheme
};
abi::pfn_interface_t query(Kind kind, abi::InterfaceId id);
void execute(Op command, abi::mdata_inf *ret, int count, abi::mdata_inf *args);
} // namespace workspace
